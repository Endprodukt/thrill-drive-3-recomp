// Absturzmeldung: schreibt bei einem Absturz Ursache, Stelle und Aufrufkette nach stderr (über den Launcher: run.log).
// Stellen stehen als "Datei+Versatz"; die Funktionen dazu nennt die Liste, die beim Bauen entsteht
// (docs/RESUME.md, tools/crash_names.py). Meldet sich selbst an, sobald das Programm geladen ist.
#include <atomic>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <ctime>
#include <dlfcn.h>
#include <execinfo.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace
{
    constexpr int kFrames = 48;
    std::atomic<bool> g_reported{false};

    // Ohne die Puffer der Laufzeit: der abgestürzte Thread könnte ihre Sperre halten.
    void say(const char *format, ...)
    {
        char line[512];
        va_list list;
        va_start(list, format);
        int n = std::vsnprintf(line, sizeof(line), format, list);
        va_end(list);
        if (n <= 0)
            return;
        if (n >= static_cast<int>(sizeof(line)))
            n = sizeof(line) - 1;
#ifdef _WIN32
        DWORD wrote = 0;
        WriteFile(GetStdHandle(STD_ERROR_HANDLE), line, static_cast<DWORD>(n), &wrote, nullptr);
#else
        [[maybe_unused]] const ssize_t wrote = ::write(2, line, static_cast<size_t>(n));
#endif
    }

    // Nur der Dateiname: im Pfad kann der Name des Nutzers stehen, und Logs werden weitergegeben.
    const char *fileName(const char *path)
    {
        const char *name = path;
        for (const char *c = path; *c; ++c)
            if (*c == '\\' || *c == '/')
                name = c + 1;
        return name;
    }

#ifdef _WIN32
    // Der Text der letzten Ausnahme dieses Threads. Beim abort() ist sie unter Windows nicht mehr zu bekommen, also
    // wird er beim Werfen gemerkt. Aufbau der Daten: ThrowInfo der x64-Laufzeit, Adressen relativ zum Modul.
    thread_local char t_thrown[240];

    void rememberException(const EXCEPTION_RECORD &record)
    {
        __try
        {
            const auto *base = reinterpret_cast<const uint8_t *>(record.ExceptionInformation[3]);
            const auto *info = reinterpret_cast<const int32_t *>(record.ExceptionInformation[2]);
            const auto *types = reinterpret_cast<const int32_t *>(base + info[3]); // Anzahl, dann die passenden Typen
            const char *text = nullptr;
            for (int i = 0; i < types[0] && !text; ++i)
            {
                const auto *type = reinterpret_cast<const int32_t *>(base + types[1 + i]); // [1] Typ, [2] Versatz im Objekt
                if (std::strcmp(reinterpret_cast<const char *>(base + type[1] + 16), ".?AVexception@std@@") == 0)
                    text = reinterpret_cast<const std::exception *>(record.ExceptionInformation[1] + type[2])->what();
            }
            std::snprintf(t_thrown, sizeof(t_thrown), "%s", text ? text : "(no text)");
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    LONG WINAPI onThrow(EXCEPTION_POINTERS *info)
    {
        const EXCEPTION_RECORD &record = *info->ExceptionRecord;
        if (record.ExceptionCode == 0xE06D7363 && record.NumberParameters == 4 && record.ExceptionInformation[2])
            rememberException(record);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    void sayException()
    {
        if (t_thrown[0])
            say("[crash] last exception of this thread: %s\n", t_thrown);
    }

    void sayPlace(const char *what, uint64_t address)
    {
        HMODULE module = nullptr;
        char path[MAX_PATH] = "";
        if (address && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                          reinterpret_cast<LPCSTR>(address), &module) &&
            GetModuleFileNameA(module, path, sizeof(path)))
            say("[crash] %s %s+0x%llx\n", what, fileName(path), static_cast<unsigned long long>(address - reinterpret_cast<uint64_t>(module)));
        else
            say("[crash] %s 0x%llx\n", what, static_cast<unsigned long long>(address));
    }

    void walk(CONTEXT context)
    {
        for (int i = 0; i < kFrames && context.Rip; ++i)
        {
            if (i)
                sayPlace("  from", context.Rip);
            DWORD64 base = 0, frame = 0;
            void *data = nullptr;
            if (PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr))
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &data, &frame, nullptr);
            else
            {
                context.Rip = *reinterpret_cast<const DWORD64 *>(context.Rsp);
                context.Rsp += 8;
            }
        }
    }

    // Sprung an die Adresse 0: der Aufrufer steht oben auf dem Stapel.
    void sayCallers(const CONTEXT &context)
    {
        CONTEXT start = context;
        __try
        {
            if (!start.Rip)
            {
                start.Rip = *reinterpret_cast<const DWORD64 *>(start.Rsp);
                start.Rsp += 8;
                sayPlace("  from", start.Rip);
            }
            walk(start);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            say("[crash]   (the rest of the stack is unreadable)\n");
        }
    }

    void sayHead(const char *reason, DWORD thread)
    {
        const auto *base = reinterpret_cast<const uint8_t *>(GetModuleHandleW(nullptr));
        const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
        SYSTEMTIME now;
        GetLocalTime(&now);
        say("\n[crash] %04d-%02d-%02d %02d:%02d:%02d, build %08lx, thread %lu: %s\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
            now.wSecond, nt->FileHeader.TimeDateStamp, thread, reason);
    }

    struct Fault
    {
        EXCEPTION_POINTERS *info;
        DWORD thread;
    };

    DWORD WINAPI reportFault(void *argument)
    {
        const Fault &fault = *static_cast<const Fault *>(argument);
        const EXCEPTION_RECORD &record = *fault.info->ExceptionRecord;
        char reason[96];
        switch (record.ExceptionCode)
        {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_IN_PAGE_ERROR:
            std::snprintf(reason, sizeof(reason), "bad memory access (%s 0x%llx)",
                          record.ExceptionInformation[0] == 0 ? "reading" : record.ExceptionInformation[0] == 1 ? "writing" : "running",
                          static_cast<unsigned long long>(record.ExceptionInformation[1]));
            break;
        case EXCEPTION_STACK_OVERFLOW:
            std::snprintf(reason, sizeof(reason), "stack overflow");
            break;
        case EXCEPTION_ILLEGAL_INSTRUCTION:
            std::snprintf(reason, sizeof(reason), "illegal instruction");
            break;
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
            std::snprintf(reason, sizeof(reason), "division by zero");
            break;
        case 0xE06D7363:
            std::snprintf(reason, sizeof(reason), "uncaught C++ exception");
            break;
        default:
            std::snprintf(reason, sizeof(reason), "exception 0x%08lx", record.ExceptionCode);
        }
        sayHead(reason, fault.thread);
        if (record.ExceptionCode == 0xE06D7363)
            sayException();
        sayPlace("at", reinterpret_cast<uint64_t>(record.ExceptionAddress));
        sayCallers(*fault.info->ContextRecord);
        return 0;
    }

    // Windows meldet den Absturz danach wie sonst auch (Ereignisanzeige).
    LONG WINAPI onFault(EXCEPTION_POINTERS *info)
    {
        if (g_reported.exchange(true))
        {
            Sleep(3000); // ein anderer Thread schreibt gerade
            return EXCEPTION_CONTINUE_SEARCH;
        }
        Fault fault{info, GetCurrentThreadId()};
        if (info->ExceptionRecord->ExceptionCode != EXCEPTION_STACK_OVERFLOW)
            reportFault(&fault);
        else if (const HANDLE helper = CreateThread(nullptr, 0, reportFault, &fault, 0, nullptr)) // hier ist kein Platz mehr
            WaitForSingleObject(helper, 3000);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    void reportHere(const char *reason)
    {
        if (g_reported.exchange(true))
            return;
        CONTEXT context;
        RtlCaptureContext(&context);
        sayHead(reason, GetCurrentThreadId());
        sayException();
        sayCallers(context);
    }

    void onAbort(int)
    {
        reportHere("the program gave up (abort)");
    }

    void onBadParameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t)
    {
        reportHere("invalid argument to a C library function");
        __fastfail(FAST_FAIL_INVALID_ARG); // wie ohne diese Meldung
    }

    const bool g_installed = [] {
        AddVectoredExceptionHandler(0, onThrow);
        SetUnhandledExceptionFilter(onFault);
        std::signal(SIGABRT, onAbort);
        _set_invalid_parameter_handler(onBadParameter);
        return true;
    }();
#else
    // abort() nach einer nicht gefangenen Ausnahme: ihr Text sagt meist schon alles.
    void sayException()
    {
        const std::exception_ptr thrown = std::current_exception();
        if (!thrown)
            return;
        try
        {
            std::rethrow_exception(thrown);
        }
        catch (const std::exception &e)
        {
            say("[crash] exception: %s\n", e.what());
        }
        catch (...)
        {
            say("[crash] exception of an unknown type\n");
        }
    }

    void onSignal(int number, siginfo_t *info, void *)
    {
        if (g_reported.exchange(true))
        {
            ::sleep(3); // ein anderer Thread schreibt gerade
            return;
        }
        const time_t now = std::time(nullptr);
        struct tm local{};
        ::localtime_r(&now, &local);
        say("\n[crash] %04d-%02d-%02d %02d:%02d:%02d, thread %ld: ", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
            local.tm_min, local.tm_sec, static_cast<long>(::syscall(SYS_gettid)));
        switch (number)
        {
        case SIGSEGV:
        case SIGBUS:
            say("bad memory access (0x%llx)\n", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(info->si_addr)));
            break;
        case SIGILL:
            say("illegal instruction\n");
            break;
        case SIGFPE:
            say("division by zero\n");
            break;
        default:
            say("the program gave up (abort)\n");
            sayException();
        }
        void *frames[kFrames];
        const int count = ::backtrace(frames, kFrames);
        for (int i = 1; i < count; ++i) // (0 ist diese Funktion)
        {
            Dl_info place{};
            if (::dladdr(frames[i], &place) && place.dli_fname)
                say("[crash]   from %s+0x%llx\n", fileName(place.dli_fname),
                    static_cast<unsigned long long>(static_cast<const char *>(frames[i]) - static_cast<const char *>(place.dli_fbase)));
            else
                say("[crash]   from %p\n", frames[i]);
        }
        ::raise(number); // es gilt wieder das Übliche (SA_RESETHAND): das Programm endet mit demselben Signal
    }

    const bool g_installed = [] {
        void *warm[1];
        ::backtrace(warm, 1); // lädt jetzt, was es braucht, und nicht erst im Absturz
        static char room[64 * 1024];
        stack_t stack{};
        stack.ss_sp = room;
        stack.ss_size = sizeof(room);
        ::sigaltstack(&stack, nullptr); // gilt für den Hauptthread
        struct sigaction action{};
        action.sa_sigaction = onSignal;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
        for (const int number : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT})
            ::sigaction(number, &action, nullptr);
        return true;
    }();
#endif
}
