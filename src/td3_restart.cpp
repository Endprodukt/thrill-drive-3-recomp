#include "td3_restart.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace
{
    bool g_wanted = false;

#ifdef _WIN32
    constexpr const wchar_t *kOld = L"TD3_RESTARTED_FROM";

    bool again()
    {
        wchar_t own[MAX_PATH * 4]{};
        if (!GetModuleFileNameW(nullptr, own, static_cast<DWORD>(std::size(own) - 1)))
            return false;
        SetEnvironmentVariableW(kOld, std::to_wstring(GetCurrentProcessId()).c_str());
        std::wstring command = GetCommandLineW();
        STARTUPINFOEXW start{};
        start.StartupInfo.cb = sizeof(start);
        // Vererbt werden nur die Ausgaben (run.log): ein vererbter Socket hielte den Anschluss des Verbunds weiter besetzt.
        std::vector<HANDLE> outputs;
        for (const DWORD which : {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE})
        {
            const HANDLE h = GetStdHandle(which);
            if (h && h != INVALID_HANDLE_VALUE && SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) && (outputs.empty() || outputs[0] != h))
                outputs.push_back(h);
        }
        std::vector<char> room;
        if (!outputs.empty())
        {
            SIZE_T size = 0;
            InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
            room.resize(size);
            start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
            if (!InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &size) ||
                !UpdateProcThreadAttribute(start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, outputs.data(), outputs.size() * sizeof(HANDLE), nullptr, nullptr))
            {
                start.lpAttributeList = nullptr;
                outputs.clear();
            }
            else
            {
                start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
                start.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
                start.StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
            }
        }
        const DWORD flags = (start.lpAttributeList ? EXTENDED_STARTUPINFO_PRESENT : 0) | (GetConsoleWindow() ? 0 : CREATE_NO_WINDOW);
        if (!start.lpAttributeList)
            start.StartupInfo.cb = sizeof(start.StartupInfo);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(own, command.data(), nullptr, nullptr, !outputs.empty(), flags, nullptr, nullptr, &start.StartupInfo, &process))
            return false;
        AllowSetForegroundWindow(process.dwProcessId);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }
#elif !defined(__ANDROID__)
    // Dasselbe Programm an derselben Stelle: wer es gestartet hat (Steam, der Launcher), behält es in der Hand.
    bool again()
    {
        std::vector<std::string> words;
        if (FILE *f = std::fopen("/proc/self/cmdline", "rb"))
        {
            std::string word;
            for (int c; (c = std::fgetc(f)) != EOF;)
                if (c)
                    word += static_cast<char>(c);
                else
                    words.push_back(std::exchange(word, {}));
            std::fclose(f);
        }
        std::vector<char *> argv;
        for (std::string &word : words)
            argv.push_back(word.data());
        argv.push_back(nullptr);
        // Alles Offene außer den Ausgaben schließt sich dabei, auch der Anschluss des Verbunds
        std::error_code ec;
        for (std::filesystem::directory_iterator it("/proc/self/fd", ec), end; !ec && it != end; it.increment(ec))
            if (const int fd = std::atoi(it->path().filename().c_str()); fd > 2)
                ::fcntl(fd, F_SETFD, FD_CLOEXEC);
        if (argv.size() > 1)
            ::execv("/proc/self/exe", argv.data());
        return false;
    }
#else
    bool again() { return false; } // (die App bietet es nicht an)
#endif
}

namespace td3
{
    void restartAsk() { g_wanted = true; }

    void restartNow()
    {
        if (!g_wanted)
            return;
        std::cout << "[td3] restart" << std::endl;
        std::fflush(nullptr);
#ifdef _WIN32
        if (GetEnvironmentVariableW(L"TD3_WAITED", nullptr, 0))
            std::_Exit(kRestartCode);
#endif
        if (!again())
            std::cerr << "[td3] the game could not be started again" << std::endl;
    }

    void restartWaitOld()
    {
#ifdef _WIN32
        wchar_t id[32]{};
        if (!GetEnvironmentVariableW(kOld, id, static_cast<DWORD>(std::size(id))))
            return;
        SetEnvironmentVariableW(kOld, nullptr);
        if (const HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, std::wcstoul(id, nullptr, 10)))
        {
            WaitForSingleObject(old, 10000);
            CloseHandle(old);
        }
#endif
    }
}
