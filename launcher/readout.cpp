#include "readout.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <winioctl.h>
#include <psapi.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "sinfl.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;

namespace
{
    using Bytes = std::vector<uint8_t>;
    using Clock = std::chrono::steady_clock;

    [[noreturn]] void fail(const std::string &text) { throw std::runtime_error(text); }

    uint32_t crc32(const uint8_t *p, size_t n)
    {
        static const auto table = [] {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < 256; ++i)
            {
                t[i] = i;
                for (int k = 0; k < 8; ++k)
                    t[i] = (t[i] >> 1) ^ (t[i] & 1 ? 0xEDB88320u : 0u);
            }
            return t;
        }();
        uint32_t crc = ~0u;
        while (n--)
            crc = (crc >> 8) ^ table[(crc ^ *p++) & 0xFF];
        return ~crc;
    }

    template <typename T>
    T get(const Bytes &b, size_t at)
    {
        T v{};
        if (at + sizeof(T) <= b.size())
            std::memcpy(&v, b.data() + at, sizeof(T));
        return v;
    }

    Bytes readFile(const fs::path &path)
    {
        std::ifstream in(path, std::ios::binary);
        return Bytes(std::istreambuf_iterator<char>(in), {});
    }

    void writeFile(const fs::path &path, const void *data, size_t size)
    {
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary);
        out.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
        out.close();
        if (!out)
            fail("could not write " + path.filename().string() + " (disk full?)");
    }

    std::string lower(std::string name)
    {
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    }

    // ---- Dateien des Nutzers ---------------------------------------------------------------------
    struct Needed
    {
        const char *name;
        size_t size;
        const char *from;
    };
    constexpr Needed kNeeded[] = {
        {"ds2430_black_gmd44jaa.bin", 40, "MAME's thrild3j.zip"},
        {"ps2_hdd_id", 128, "MAME's thrild3j.zip"},
        {"ps2_nvram", 1024, "MAME's thrild3j.zip"},
        {"ps2-0190j-20030822.bin", 4u << 20, "MAME's kpython2.zip"},
        {"kek.bin", 16, "key file"},
        {"eks.bin", 1024, "key file"},
        {"cks.bin", 96, "key file"},
    };
    constexpr const char *kBios = "ps2-0190j-20030822.bin";
    constexpr size_t kLargestZip = 64u << 20;

    const Needed *needed(const std::string &name)
    {
        for (const Needed &n : kNeeded)
            if (name == n.name)
                return &n;
        return nullptr;
    }

    // Nur das Nötige des ZIP-Formats: das Verzeichnis am Ende, gespeicherte und mit Deflate gepackte Dateien
    void searchZip(const Bytes &zip, std::map<std::string, Bytes> &found)
    {
        if (zip.size() < 22)
            return;
        size_t end = zip.size() - 22;
        while (end && get<uint32_t>(zip, end) != 0x06054b50)
            --end;
        if (get<uint32_t>(zip, end) != 0x06054b50)
            return;
        const uint16_t count = get<uint16_t>(zip, end + 10);
        size_t at = get<uint32_t>(zip, end + 16);
        for (uint16_t i = 0; i < count && at + 46 <= zip.size() && get<uint32_t>(zip, at) == 0x02014b50; ++i)
        {
            const uint16_t method = get<uint16_t>(zip, at + 10), nameLength = get<uint16_t>(zip, at + 28);
            const uint32_t crc = get<uint32_t>(zip, at + 16), packed = get<uint32_t>(zip, at + 20), size = get<uint32_t>(zip, at + 24);
            const size_t local = get<uint32_t>(zip, at + 42);
            if (at + 46 + nameLength > zip.size())
                return;
            std::string name(reinterpret_cast<const char *>(zip.data()) + at + 46, nameLength);
            name = lower(name.substr(name.find_last_of('/') + 1));
            at += 46u + nameLength + get<uint16_t>(zip, at + 30) + get<uint16_t>(zip, at + 32);
            const Needed *want = needed(name);
            const size_t data = local + 30 + get<uint16_t>(zip, local + 26) + get<uint16_t>(zip, local + 28);
            if (!want || size != want->size || found.count(name) || data + packed > zip.size())
                continue;
            Bytes out(size);
            if (method == 0 && packed == size)
                std::memcpy(out.data(), zip.data() + data, size);
            else if (method != 8 || sinflate(out.data(), static_cast<int>(size), zip.data() + data, static_cast<int>(packed)) != static_cast<int>(size))
                continue;
            if (crc32(out.data(), out.size()) == crc)
                found[name] = std::move(out);
        }
    }

    // ---- td3.elf ---------------------------------------------------------------------------------
    // Aufbau wie in tools/make_elf.py, dort stehen auch die Gründe.
    constexpr uint32_t kEeSize = 32u << 20, kIopSize = 2u << 20, kEntry = 0x2ff000, kBootSize = 0x100;
    constexpr uint32_t kApp = 0x300000, kAppGp = 0x4a70f0, kAppStart = 0x37acd0, kCtors = 0x49ebb0, kCtorsEnd = 0x49ebc8, kStackTop = 0x2e53f0;
    enum Source { Running, Loaded, Boot, Nothing };
    struct Section
    {
        const char *name;
        uint32_t start, end;
        Source source;
        bool code;
    };
    constexpr Section kLayout[] = {
        {".text", 0x100000, 0x197000, Running, true},
        {".data", 0x197000, 0x2f0000, Loaded, false},
        {".boot", kEntry, kEntry + kBootSize, Boot, true},
        {".app.text", 0x300000, 0x421100, Running, true},
        {".app.vu", 0x421100, 0x435f00, Loaded, false},
        {".app.data", 0x435f00, 0x49e800, Loaded, false},
        {".app.init", 0x49e800, 0x49ebb0, Loaded, true},
        {".app.ctors", 0x49ebb0, 0x49ff80, Loaded, false},
        {".app.bss", 0x49ff80, 0x1fb4c80, Nothing, false},
    };
    // Prüfsummen der Teile, die bei jedem Start gleich sind: das Programm des Spiels und seine Daten vor dem ersten Schreibzugriff
    constexpr uint32_t kTextEnd = 0x421100, kDataEnd = 0x49ff80;
    constexpr uint32_t kTextCrc = 0x9eb58f36, kDataCrc = 0x6a4e0714;

    Bytes bootCode(const Bytes &loaded)
    {
        std::vector<uint32_t> code;
        const auto li = [&](uint32_t r, uint32_t v) {
            code.push_back(0x3c000000 | r << 16 | v >> 16);
            code.push_back(0x34000000 | r << 21 | r << 16 | (v & 0xffff));
        };
        const auto jal = [&](uint32_t target) { code.push_back(0x0c000000 | target >> 2), code.push_back(0); };
        li(29, kStackTop - 0x40);
        li(28, kAppGp);
        code.insert(code.end(), {0x24040001, 0x2405001e, 0x24030029, 0x0000000c}); // ChangeThreadPriority(1, 30)
        for (uint32_t a = kCtors; a < kCtorsEnd; a += 4)
            jal(get<uint32_t>(loaded, a));
        code.insert(code.end(), {0x24040000, 0x24050000});
        jal(kAppStart);
        const uint32_t loop = kEntry + static_cast<uint32_t>(code.size()) * 4;
        code.insert(code.end(), {0x24030032, 0x0000000c, 0x08000000 | loop >> 2, 0}); // SleepThread, danach zurück
        Bytes out(kBootSize);
        std::memcpy(out.data(), code.data(), code.size() * 4);
        return out;
    }

    Bytes buildElf(const Bytes &running, const Bytes &loaded)
    {
        constexpr uint32_t count = static_cast<uint32_t>(std::size(kLayout)), head = 52, programSize = 32, sectionSize = 40;
        Bytes out;
        const auto put = [&](std::initializer_list<uint32_t> words, size_t width = 4) {
            for (uint32_t w : words)
                out.insert(out.end(), reinterpret_cast<uint8_t *>(&w), reinterpret_cast<uint8_t *>(&w) + width);
        };
        std::string names(1, '\0');
        std::vector<uint32_t> nameAt, offsets;
        uint32_t offset = (head + programSize * count + 0xfff) & ~0xfffu;
        for (const Section &s : kLayout)
        {
            nameAt.push_back(static_cast<uint32_t>(names.size()));
            names += s.name;
            names += '\0';
            offsets.push_back(offset);
            offset = (offset + (s.source == Nothing ? 0 : s.end - s.start) + 0xfff) & ~0xfffu;
        }
        nameAt.push_back(static_cast<uint32_t>(names.size()));
        names += ".shstrtab";
        names += '\0';
        const uint32_t tableAt = (offset + static_cast<uint32_t>(names.size()) + 15) & ~15u;

        out = {0x7f, 'E', 'L', 'F', 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        put({2, 8}, 2);
        put({1, kEntry, head, tableAt, 0x20924001});
        put({head, programSize, count, sectionSize, count + 2, count + 1}, 2);
        for (uint32_t i = 0; i < count; ++i)
        {
            const Section &s = kLayout[i];
            put({1, offsets[i], s.start, s.start, s.source == Nothing ? 0 : s.end - s.start, s.end - s.start, s.code ? 5u : 6u, 0x1000});
        }
        const Bytes boot = bootCode(loaded);
        for (uint32_t i = 0; i < count; ++i)
        {
            const Section &s = kLayout[i];
            out.resize(offsets[i]);
            if (s.source == Boot)
                out.insert(out.end(), boot.begin(), boot.end());
            else if (s.source != Nothing)
                out.insert(out.end(), (s.source == Running ? running : loaded).begin() + s.start, (s.source == Running ? running : loaded).begin() + s.end);
        }
        out.resize(offset);
        out.insert(out.end(), names.begin(), names.end());
        out.resize(tableAt + sectionSize);
        for (uint32_t i = 0; i < count; ++i)
        {
            const Section &s = kLayout[i];
            put({nameAt[i], s.source == Nothing ? 8u : 1u, s.code ? 6u : 3u, s.start, offsets[i], s.end - s.start, 0, 0, 16, 0});
        }
        put({nameAt[count], 3, 0, 0, offset, static_cast<uint32_t>(names.size()), 0, 0, 1, 0});
        return out;
    }

    // ---- Emulator --------------------------------------------------------------------------------
    struct Module
    {
        const char *file;
        uint32_t size, crc;
    };
    constexpr Module kModules[] = {
        {"cri_adxi.irx", 75133, 0x15b00a28},
        {"korgivag.irx", 131336, 0xaef28ad7},
        {"libsd.irx", 28661, 0xb0a0f759},
    };

    // Das Festplattenabbild als Datei mit Lücken: 40 GB groß, belegt aber nur, was wirklich darauf steht
    void writeDisk(const fs::path &chd, const fs::path &target, td3::InstallProgress &progress)
#ifdef _WIN32
    {
        const HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            fail("could not create the temporary disk image");
        DWORD got = 0;
        const bool sparse = DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &got, nullptr);
        try
        {
            if (!sparse)
                fail("the folder of the game must be on an NTFS drive");
            const auto seek = [&](uint64_t to) {
                LARGE_INTEGER at;
                at.QuadPart = static_cast<LONGLONG>(to);
                return SetFilePointerEx(file, at, nullptr, FILE_BEGIN) != 0;
            };
            const uint64_t size = td3::expandDisk(chd, progress, [&](uint64_t at, const uint8_t *data, size_t n) {
                if (!seek(at) || !WriteFile(file, data, static_cast<DWORD>(n), &got, nullptr) || got != n)
                    fail("could not write (disk full?)");
            });
            if (!seek(size) || !SetEndOfFile(file))
                fail("could not write (disk full?)");
        }
        catch (...)
        {
            CloseHandle(file);
            throw;
        }
        CloseHandle(file);
    }
#else
    {
        const int file = ::open(target.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (file < 0)
            fail("could not create the temporary disk image");
        try
        {
            const uint64_t size = td3::expandDisk(chd, progress, [&](uint64_t at, const uint8_t *data, size_t n) {
                while (n)
                {
                    const ssize_t wrote = ::pwrite(file, data, n, static_cast<off_t>(at));
                    if (wrote < 0 && errno == EINTR)
                        continue;
                    if (wrote <= 0)
                        fail("could not write (disk full?)");
                    at += static_cast<uint64_t>(wrote), data += wrote, n -= static_cast<size_t>(wrote);
                }
            });
            if (::ftruncate(file, static_cast<off_t>(size)) != 0)
                fail("the drive of the game's folder does not take files of 40 GB with holes (use ext4 or btrfs)");
        }
        catch (...)
        {
            ::close(file);
            throw;
        }
        ::close(file);
    }
#endif

    std::string text(const fs::path &path)
    {
        const std::u8string s = path.u8string();
        return {s.begin(), s.end()};
    }

    // Das Spiel startet nur mit eingebauter Netzwerkkarte. An die Loopback-Schnittstelle gebunden, erreicht sie niemanden,
    // die Windows-Firewall fragt nicht nach, und es geht auch ohne Netzwerkverbindung.
    std::string loopbackAdapter()
#ifdef _WIN32
    {
        ULONG size = 0;
        GetAdaptersAddresses(AF_UNSPEC, 0, nullptr, nullptr, &size);
        Bytes buffer(size);
        auto *adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
        if (!size || GetAdaptersAddresses(AF_UNSPEC, 0, nullptr, adapter, &size) != NO_ERROR)
            adapter = nullptr;
        for (; adapter; adapter = adapter->Next)
            if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
                return adapter->AdapterName;
        fail("Windows reports no loopback interface (127.0.0.1)");
    }
#else
    {
        return "lo";
    }
#endif

    // Der Fork liegt dem Paket als eine Datei bei (ein ZIP mit nur dem, was dieser eine Lauf braucht) und wird für den
    // Lauf in den Arbeitsordner gepackt, der danach wieder verschwindet.
    void unpack(const fs::path &pak, const fs::path &target)
    {
        const Bytes zip = readFile(pak);
        size_t end = zip.size() < 22 ? 0 : zip.size() - 22;
        while (end && get<uint32_t>(zip, end) != 0x06054b50)
            --end;
        if (zip.size() < 22 || get<uint32_t>(zip, end) != 0x06054b50)
            fail("the setup file of the package is damaged; unpack the whole package again");
        const uint16_t count = get<uint16_t>(zip, end + 10);
        size_t at = get<uint32_t>(zip, end + 16);
        for (uint16_t i = 0; i < count && at + 46 <= zip.size() && get<uint32_t>(zip, at) == 0x02014b50; ++i)
        {
            const uint16_t method = get<uint16_t>(zip, at + 10), nameLength = get<uint16_t>(zip, at + 28);
            const uint32_t packed = get<uint32_t>(zip, at + 20), size = get<uint32_t>(zip, at + 24);
            const size_t local = get<uint32_t>(zip, at + 42);
            const std::string name(reinterpret_cast<const char *>(zip.data()) + at + 46, nameLength);
            at += 46u + nameLength + get<uint16_t>(zip, at + 30) + get<uint16_t>(zip, at + 32);
            if (name.empty() || name.back() == '/' || name.find("..") != std::string::npos || name.front() == '/' || name.find(':') != std::string::npos)
                continue;
            const size_t data = local + 30 + get<uint16_t>(zip, local + 26) + get<uint16_t>(zip, local + 28);
            Bytes out(size);
            if (data + packed > zip.size() ||
                (method == 0 ? packed != size : method != 8 || sinflate(out.data(), static_cast<int>(size), zip.data() + data, static_cast<int>(packed)) != static_cast<int>(size)))
                fail("the setup file of the package is damaged; unpack the whole package again");
            if (method == 0)
                std::memcpy(out.data(), zip.data() + data, size);
            const fs::path file = target / fs::path(std::u8string(name.begin(), name.end()));
            fs::create_directories(file.parent_path());
            writeFile(file, out.data(), out.size());
        }
    }

    void writeSettings(const fs::path &emulator, const fs::path &work, bool fast)
    {
        const std::string ini = "[UI]\nSettingsVersion = 1\nConfirmShutdown = false\n"
                                "[AutoUpdater]\nCheckAtStartup = false\n"
                                "[Folders]\nBios = " + text(work / "bios") + "\nMemoryCards = " + text(work / "memcards") + "\nCache = " + text(work / "cache") +
                                "\nLogs = " + text(work / "logs") + "\n"
                                "[Filenames]\nBIOS = " + kBios + "\n"
                                "[EmuCore/GS]\nRenderer = 11\nFrameLimitEnable = " + (fast ? "false" : "true") + "\n"
                                "[Framerate]\nNominalScalar = " + (fast ? "10" : "1") + "\n"
                                "[SPU2/Output]\nOutputModule = nullout\n"
                                "[DEV9/Eth]\nEthEnable = true\nEthApi = Sockets\nEthDevice = " + loopbackAdapter() + "\n"
                                "[DEV9/Hdd]\nHddEnable = true\nHddFile = " + text(work / "disk.img") + "\nHddIdFile = " + text(work / "ps2_hdd_id") + "\n"
                                "[Python2/System]\nIlinkIdFile = " + text(work / "ps2_nvram") + "\n"
                                "[Python2/Game]\nDongleBlackFile = " + text(work / "ds2430_black_gmd44jaa.bin") + "\nDIPSW2 = true\nGameType = 4\n";
#ifdef _WIN32
        writeFile(emulator / "inis/PCSX2.ini", ini.data(), ini.size());
#else
        writeFile(emulator / "home/PCSX2/inis/PCSX2.ini", ini.data(), ini.size()); // (XDG_CONFIG_HOME, siehe Emulator)
#endif
    }

#ifdef _WIN32
    constexpr std::chrono::milliseconds kPause{10};

    class Emulator
    {
    public:
        Emulator(const fs::path &folder, const fs::path &log)
        {
            // Ein eigener Desktop, damit weder Fenster noch Meldungen erscheinen; die Auftragsgruppe beendet den Emulator mit uns.
            wchar_t desktop[] = L"ThrillDrive3Setup";
            m_desktop = CreateDesktopW(desktop, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
            m_job = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
            const fs::path exe = folder / "pcsx2-qtx64-avx2.exe";
            std::wstring command = L"\"" + exe.wstring() + L"\" -bios -logfile \"" + log.wstring() + L"\"";
            STARTUPINFOW start{};
            start.cb = sizeof(start);
            start.lpDesktop = m_desktop ? desktop : nullptr;
            if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, folder.c_str(), &start, &m_process))
            {
                close();
                fail("the bundled PCSX2 could not be started");
            }
            AssignProcessToJobObject(m_job, m_process.hProcess);
            ResumeThread(m_process.hThread);
        }
        ~Emulator() { close(); }
        Emulator(const Emulator &) = delete;
        Emulator &operator=(const Emulator &) = delete;

        bool running() const { return WaitForSingleObject(m_process.hProcess, 0) == WAIT_TIMEOUT; }

        void hold(bool) const {}

        bool read(uint64_t address, void *to, size_t size) const
        {
            SIZE_T got = 0;
            return ReadProcessMemory(m_process.hProcess, reinterpret_cast<const void *>(address), to, size, &got) && got == size;
        }

        // Der Fork exportiert Zeiger auf seinen Speicher: EEmem und IOPmem, 0 solange nichts läuft.
        bool findMemory()
        {
            HMODULE module = nullptr;
            DWORD bytes = 0;
            if (!EnumProcessModulesEx(m_process.hProcess, &module, sizeof(module), &bytes, LIST_MODULES_64BIT) || !module)
                return false;
            const uint64_t base = reinterpret_cast<uint64_t>(module);
            uint32_t header = 0, table = 0;
            IMAGE_EXPORT_DIRECTORY exports{};
            if (!read(base + 0x3c, &header, 4) || !read(base + header + 24 + 112, &table, 4) || !read(base + table, &exports, sizeof(exports)))
                return false;
            ee = iop = 0;
            for (uint32_t i = 0; i < exports.NumberOfNames; ++i)
            {
                uint32_t name = 0, function = 0;
                uint16_t index = 0;
                char word[8]{};
                if (!read(base + exports.AddressOfNames + 4 * i, &name, 4) || !read(base + name, word, sizeof(word)))
                    continue;
                uint64_t *to = std::memcmp(word, "EEmem", 6) == 0 ? &ee : std::memcmp(word, "IOPmem", 7) == 0 ? &iop : nullptr;
                if (to && read(base + exports.AddressOfNameOrdinals + 2 * i, &index, 2) && read(base + exports.AddressOfFunctions + 4 * index, &function, 4))
                    read(base + function, to, 8);
            }
            return ee && iop;
        }

        uint64_t ee = 0, iop = 0;

    private:
        void close()
        {
            if (m_process.hProcess)
            {
                TerminateProcess(m_process.hProcess, 0);
                WaitForSingleObject(m_process.hProcess, 10000);
                CloseHandle(m_process.hThread);
                CloseHandle(m_process.hProcess);
            }
            CloseHandle(m_job);
            if (m_desktop)
                CloseDesktop(m_desktop);
        }

        HDESK m_desktop = nullptr;
        HANDLE m_job = nullptr;
        PROCESS_INFORMATION m_process{};
    };
#else
    // Der Stand gleich nach dem Laden besteht nur Millisekunden.
    constexpr std::chrono::milliseconds kPause{1};

    class Emulator
    {
    public:
        Emulator(const fs::path &folder, const fs::path &log)
        {
            const fs::path exe = folder / "usr/bin/pcsx2-qt", home = folder / "home";
            std::error_code ec;
            fs::permissions(exe, fs::perms::owner_all, ec);
            // Ohne Fenster (Qts Plugin "offscreen") und mit eigenem Einstellungsordner. Die Umgebung entsteht vor fork():
            // im Kind darf bis execve nichts mehr Speicher anfordern.
            std::vector<std::string> values;
            for (char **e = environ; *e; ++e)
                if (const std::string v = *e; !v.starts_with("LD_") && !v.starts_with("QT_") && !v.starts_with("XDG_CONFIG_HOME=") && !v.starts_with("HOME="))
                    values.push_back(v);
            values.push_back("QT_QPA_PLATFORM=xcb");
            values.push_back("LD_PRELOAD=" + text(folder / "stand_ins.so"));
            values.push_back("HOME=" + text(home));
            values.push_back("XDG_CONFIG_HOME=" + text(home));
            std::vector<char *> environment;
            for (std::string &v : values)
                environment.push_back(v.data());
            environment.push_back(nullptr);
            std::string program = text(exe), logName = text(log), start = text(folder), bios = "-bios";
            char *arguments[] = {program.data(), bios.data(), nullptr};
            const pid_t parent = ::getpid();
            m_pid = ::fork();
            if (m_pid == 0)
            {
                ::prctl(PR_SET_PDEATHSIG, SIGKILL); // endet mit uns
                ::setpgid(0, 0);
                if (const int nowhere = ::open("/dev/null", O_RDONLY); nowhere >= 0)
                    ::dup2(nowhere, 0);
                if (const int output = ::open(logName.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644); output >= 0)
                    ::dup2(output, 1), ::dup2(output, 2);
                if (::getppid() == parent && ::chdir(start.c_str()) == 0)
                    ::execve(program.c_str(), arguments, environment.data());
                ::_exit(127);
            }
            if (m_pid < 0)
                fail("the bundled PCSX2 could not be started");
        }
        ~Emulator()
        {
            if (m_pid <= 0)
                return;
            ::kill(-m_pid, SIGKILL);
            ::kill(m_pid, SIGKILL);
            ::waitpid(m_pid, nullptr, 0);
        }
        Emulator(const Emulator &) = delete;
        Emulator &operator=(const Emulator &) = delete;

        bool running()
        {
            if (m_pid > 0 && ::waitpid(m_pid, nullptr, WNOHANG) == m_pid)
                m_pid = 0;
            return m_pid > 0;
        }

        // Hält die Maschine an, solange gelesen wird
        void hold(bool on) const
        {
            if (m_pid > 0)
                ::kill(m_pid, on ? SIGSTOP : SIGCONT);
        }

        bool read(uint64_t address, void *to, size_t size) const
        {
            const iovec own{to, size}, other{reinterpret_cast<void *>(address), size};
            return m_pid > 0 && ::process_vm_readv(m_pid, &own, 1, &other, 1, 0) == static_cast<ssize_t>(size);
        }

        // Der Fork hält den Speicher der Maschine in einem gemeinsamen Speicherbereich "pcsx2_<pid>": vorn der des EE,
        // ab 64 MB der des IOP (HostMemoryMap in seinem System.h).
        bool findMemory()
        {
            constexpr uint64_t kIopAt = 0x4000000;
            std::ifstream maps("/proc/" + std::to_string(m_pid) + "/maps");
            const std::string name = "pcsx2_" + std::to_string(m_pid);
            // Der Fork schützt einzelne Seiten, der Bereich zerfällt dadurch in viele Zeilen; er kann auch mehrfach eingeblendet
            // sein. Gesucht ist der Anfang, zu dem beide Teile gehören.
            std::vector<uint64_t> starts;
            ee = iop = 0;
            for (std::string line; !ee && std::getline(maps, line);)
            {
                unsigned long long from = 0, to = 0, offset = 0;
                if (line.find(name) == std::string::npos || std::sscanf(line.c_str(), "%llx-%llx %*s %llx", &from, &to, &offset) != 3)
                    continue;
                const uint64_t start = from - offset;
                if (offset == 0)
                    starts.push_back(start);
                if (offset <= kIopAt && offset + (to - from) > kIopAt && std::find(starts.begin(), starts.end(), start) != starts.end())
                    ee = start, iop = start + kIopAt;
            }
            return ee && iop;
        }

        uint64_t ee = 0, iop = 0;

    private:
        pid_t m_pid = -1;
    };
#endif

    struct Readout
    {
        Bytes running, loaded;
        std::map<std::string, Bytes> modules;
        bool complete() const { return !running.empty() && !loaded.empty() && modules.size() == std::size(kModules); }
    };

    // Liest mit, bis alles da ist. Jeder Teil zählt erst, wenn seine Prüfsumme stimmt.
    void watch(Emulator &emulator, Readout &out, std::chrono::seconds limit, const td3::InstallProgress &progress)
    {
        const auto end = Clock::now() + limit;
        const auto pause = [&] {
            if (progress.cancel)
                fail("cancelled");
            std::this_thread::sleep_for(kPause);
            return Clock::now() < end && emulator.running();
        };
        while (!emulator.findMemory())
            if (!pause())
                return;
        Bytes ee(kEeSize), iop(kIopSize);
        do
        {
            uint8_t mark[4]{}, ctors[4]{};
            const bool found = (out.loaded.empty() || out.running.empty()) && emulator.read(emulator.ee + kApp, mark, 4) && std::memcmp(mark, "MWo3", 4) == 0;
            if (found)
                emulator.hold(true);
            if (found && emulator.read(emulator.ee + kCtors, ctors, 4) && get<uint32_t>(Bytes(ctors, ctors + 4), 0) && emulator.read(emulator.ee, ee.data(), ee.size()))
            {
                if (out.loaded.empty() && crc32(ee.data() + kTextEnd, kDataEnd - kTextEnd) == kDataCrc)
                    out.loaded = ee;
                if (out.running.empty() && crc32(ee.data() + kApp, kTextEnd - kApp) == kTextCrc)
                    out.running = ee;
            }
            if (found)
                emulator.hold(false);
            if (out.modules.size() < std::size(kModules) && emulator.read(emulator.iop, iop.data(), iop.size()))
                for (size_t at = 0; at + 4 <= iop.size(); at += 4)
                    if (get<uint32_t>(iop, at) == 0x464c457f)
                        for (const Module &m : kModules)
                            if (at + m.size <= iop.size() && !out.modules.count(m.file) && crc32(iop.data() + at, m.size) == m.crc)
                                out.modules[m.file].assign(iop.begin() + static_cast<ptrdiff_t>(at), iop.begin() + static_cast<ptrdiff_t>(at + m.size));
        } while (!out.complete() && pause());
    }
}

namespace td3
{
    void MachineFiles::search(const fs::path &folder, bool subfolders)
    {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        {
            if (!subfolders)
                it.disable_recursion_pending();
            std::error_code failed;
            if (!it->is_regular_file(failed))
                continue;
            const std::string name = lower(text(it->path().filename()));
            const uintmax_t size = it->file_size(failed);
            if (const Needed *want = needed(name); want && size == want->size && !found.count(name))
                found[name] = readFile(it->path());
            else if (name.ends_with(".zip") && size <= kLargestZip && (subfolders || name == "thrild3j.zip" || name == "kpython2.zip"))
                searchZip(readFile(it->path()), found);
        }
    }

    std::string MachineFiles::missing() const
    {
        std::string out;
        for (const Needed &n : kNeeded)
            if (!found.count(n.name))
                out += (out.empty() ? "" : ", ") + std::string(n.name) + " (" + n.from + ")";
        return out;
    }

    std::string readProgramFiles(const fs::path &chd, const MachineFiles &machine, const fs::path &package, const fs::path &work, const fs::path &elf,
                                 InstallProgress &progress)
    {
        const fs::path emulator = work / "machine";
        std::string error;
        const fs::path log = elf / "setup.log"; // bleibt nur nach einem Fehler liegen
        std::error_code ec;
        try
        {
            fs::remove_all(work);
            fs::create_directories(elf / "iop");
            for (const char *folder : {"bios", "memcards", "cache", "logs"})
                fs::create_directories(work / folder);
            for (const auto &[name, data] : machine.found)
                writeFile(name == kBios || name.ends_with("k.bin") || name.ends_with("ks.bin") ? work / "bios" / name : work / name, data.data(), data.size());
            unpack(package, emulator);
            writeDisk(chd, work / "disk.img", progress);
            progress.total = 0; // ab hier ist die Dauer nicht bekannt

            // Zuerst so schnell es geht; entgeht uns dabei der Augenblick nach dem Laden, noch einmal im normalen Tempo.
            Readout out;
            for (const bool fast : {true, false})
            {
                writeSettings(emulator, work, fast);
                // Der Fork stürzt auf einem ausgelasteten Rechner manchmal gleich beim Start ab: dann noch einmal.
                for (int start = 0; start < 10 && !out.complete(); ++start)
                {
                    Emulator machineRun(emulator, log);
                    watch(machineRun, out, std::chrono::seconds(fast ? 90 : 240), progress);
                    if (machineRun.running())
                        break;
                }
                if (out.complete())
                    break;
            }
            if (!out.complete())
                fail("PCSX2 did not reach the game; check the files in \"roms\" (details: data/elf/setup.log)");
            for (const auto &[name, data] : out.modules)
                writeFile(elf / "iop" / name, data.data(), data.size());
            const Bytes program = buildElf(out.running, out.loaded);
            writeFile(elf / "td3.elf", program.data(), program.size());
            fs::remove(log, ec);
        }
        catch (const std::exception &e)
        {
            error = e.what();
        }
        fs::remove_all(work, ec);
        return error;
    }
}
