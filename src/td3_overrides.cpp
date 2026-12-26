// Thrill Drive 3: Anbindung des übersetzten Spiels an den PC.
// Ersetzt Konamis AVS-Systemschicht (Dateien, Log, Netzwerk) und den Zugang zur P2IO-Platine.
#include "game_overrides.h"
#include "ps2_runtime.h"
#include "ps2_syscalls.h"
#include "runtime/ee_scheduler.h"
#include "td3_factory.h"
#include "td3_io.h"
#include "td3_link.h"
#include "td3_settings.h"
#include "td3_traffic.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef _WIN32
#define _ftelli64 ftello
#define _fseeki64 fseeko
#endif

namespace fs = std::filesystem;

namespace
{
    constexpr uint32_t kRamMask = 0x01ffffffu;

    uint8_t *ptr(uint8_t *rdram, uint32_t a) { return rdram + (a & kRamMask); }
    const char *str(uint8_t *rdram, uint32_t a) { return a ? reinterpret_cast<const char *>(ptr(rdram, a)) : "(null)"; }

    // Rückgabe an den Aufrufer, wie es die erzeugten Stubs tun.
    void ret(R5900Context *ctx, int32_t v)
    {
        setReturnS32(ctx, v);
        ctx->pc = getRegU32(ctx, 31);
    }

    fs::path dirFromEnv(const char *name, const char *fallback)
    {
        const char *v = std::getenv(name);
        return v && *v ? fs::path(v) : fs::path(fallback);
    }

    // ---- Dateien -------------------------------------------------------------------------------
    struct File
    {
        FILE *f = nullptr;
        bool async = false; // mit SCE_NOWAIT geöffnet: sceRead meldet sofort die angeforderte Länge
        bool systemData = false; // data/system.afs
        bool config = false;     // config.xml zum Schreiben: nach dem Schließen gehen die Optionen in thrilldrive3.ini
        bool network = false;    // network.xml zum Schreiben: nach dem Schließen wieder die eigene NETWORK ID (Raum)
    };
    std::unordered_map<int32_t, File> g_files;
    constexpr int32_t kFirstFile = 0x100;

    // pfs1:/... und / zeigen auf die entpackte Spielpartition, /dev/... auf den Speicherordner.
    bool hostPath(std::string name, fs::path &out)
    {
        static const fs::path game = dirFromEnv("TD3_GAME_DIR", "../game");
        static const fs::path save = dirFromEnv("TD3_SAVE_DIR", "../save");
        const bool saved = name.rfind("/dev/", 0) == 0;
        if (saved)
            name = name.substr(5);
        else if (const size_t colon = name.find(':'); colon != std::string::npos)
            name = name.substr(colon + 1);
        while (!name.empty() && (name.front() == '/' || name.front() == '\\'))
            name.erase(0, 1);
        const fs::path rel = fs::path(name).lexically_normal();
        if (rel.empty() || rel.is_absolute() || rel.has_root_name())
            return false;
        for (const auto &part : rel)
            if (part == "..")
                return false;
        out = (saved ? save : game) / rel;
        return true;
    }

    // Kalibrierung, wie das Spiel sie selbst schreibt, bei jedem Start neu: ein Lenkrad wird im Launcher eingestellt, nie
    // hier. Die Anschläge entsprechen td3_io.cpp (0..0xFFFF, Mitte 0x8000). Die Lenkung hat den Rand, den die Kalibrierung
    // des Spiels lässt (0x0889..0xF777): voller Einschlag kurz vor dem Anschlag. set = 7: Lenkung, Gas und Bremse kalibriert.
    constexpr uint8_t kHwParam[] = {
        0xA0, 0x21, 0x00, 0x00, 0x83, 0x01, 0x08, 0x68, 0x77, 0x70, 0x61, 0x72, 0x61, 0x6D, 0x00, 0x01,
        0x07, 0x61, 0x6E, 0x61, 0x6C, 0x6F, 0x67, 0x00, 0x06, 0x07, 0x62, 0x72, 0x61, 0x6B, 0x65, 0x31,
        0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFE, 0x06, 0x07, 0x62, 0x72, 0x61, 0x6B, 0x65, 0x30, 0x00, 0x00,
        0x00, 0x00, 0x00, 0xFE, 0x06, 0x07, 0x61, 0x63, 0x63, 0x65, 0x6C, 0x31, 0x00, 0x00, 0x00, 0xFF,
        0xFF, 0xFE, 0x06, 0x07, 0x61, 0x63, 0x63, 0x65, 0x6C, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFE,
        0x06, 0x07, 0x73, 0x74, 0x65, 0x65, 0x72, 0x32, 0x00, 0x00, 0x00, 0x80, 0x00, 0xFE, 0x06, 0x07,
        0x73, 0x74, 0x65, 0x65, 0x72, 0x31, 0x00, 0x00, 0x00, 0xF7, 0x77, 0xFE, 0x06, 0x07, 0x73, 0x74,
        0x65, 0x65, 0x72, 0x30, 0x00, 0x00, 0x00, 0x08, 0x89, 0xFE, 0x06, 0x04, 0x73, 0x65, 0x74, 0x00,
        0x00, 0x00, 0x00, 0x07, 0xFE, 0xFE, 0xFE, 0xFF,
    };
    void ensureCalibration(const fs::path &p)
    {
        static bool done = false;
        std::error_code ec;
        if (p.filename() != "hwparam.xml" || done)
            return;
        done = true;
        fs::create_directories(p.parent_path(), ec);
        if (FILE *f = std::fopen(p.string().c_str(), "wb"))
        {
            std::fwrite(kHwParam, 1, sizeof(kHwParam), f);
            std::fclose(f);
        }
    }

    // Einstellungen des Testmenüs in der Werkseinstellung, für den ersten Start
    constexpr uint8_t kConfig[] = {
        0xA0, 0x21, 0x00, 0x01, 0xB3, 0x01, 0x07, 0x63, 0x6F, 0x6E, 0x66, 0x69, 0x67, 0x00, 0x01, 0x08,
        0x6E, 0x65, 0x74, 0x77, 0x6F, 0x72, 0x6B, 0x00, 0x03, 0x09, 0x67, 0x72, 0x6F, 0x75, 0x70, 0x5F,
        0x69, 0x64, 0x00, 0x00, 0xFE, 0x03, 0x09, 0x6E, 0x65, 0x74, 0x5F, 0x6A, 0x6F, 0x69, 0x6E, 0x00,
        0x01, 0xFE, 0x03, 0x0B, 0x63, 0x61, 0x62, 0x69, 0x6E, 0x65, 0x74, 0x5F, 0x69, 0x64, 0x00, 0x00,
        0xFE, 0xFE, 0x01, 0x05, 0x63, 0x6F, 0x69, 0x6E, 0x00, 0x03, 0x05, 0x6A, 0x6F, 0x69, 0x6E, 0x00,
        0x00, 0xFE, 0x03, 0x09, 0x63, 0x6F, 0x6E, 0x74, 0x69, 0x6E, 0x75, 0x65, 0x00, 0x00, 0xFE, 0x03,
        0x06, 0x73, 0x74, 0x61, 0x72, 0x74, 0x00, 0x01, 0xFE, 0x03, 0x06, 0x73, 0x6C, 0x6F, 0x74, 0x30,
        0x00, 0x00, 0xFE, 0x03, 0x06, 0x73, 0x74, 0x61, 0x63, 0x6B, 0x00, 0x00, 0xFE, 0x03, 0x05, 0x66,
        0x72, 0x65, 0x65, 0x00, 0x00, 0xFE, 0xFE, 0x01, 0x08, 0x67, 0x61, 0x6D, 0x65, 0x6F, 0x70, 0x74,
        0x00, 0x03, 0x10, 0x73, 0x65, 0x61, 0x74, 0x5F, 0x62, 0x65, 0x6C, 0x74, 0x5F, 0x70, 0x6F, 0x77,
        0x65, 0x72, 0x00, 0x02, 0xFE, 0x03, 0x0C, 0x75, 0x73, 0x61, 0x5F, 0x73, 0x68, 0x69, 0x6D, 0x6D,
        0x65, 0x72, 0x00, 0x05, 0xFE, 0x03, 0x0C, 0x63, 0x72, 0x61, 0x73, 0x68, 0x5F, 0x6C, 0x65, 0x76,
        0x65, 0x6C, 0x00, 0x05, 0xFE, 0x03, 0x0C, 0x73, 0x70, 0x65, 0x65, 0x64, 0x5F, 0x6D, 0x65, 0x74,
        0x65, 0x72, 0x00, 0x00, 0xFE, 0x03, 0x09, 0x63, 0x75, 0x72, 0x72, 0x65, 0x6E, 0x63, 0x79, 0x00,
        0x00, 0xFE, 0x03, 0x09, 0x6C, 0x61, 0x6E, 0x67, 0x75, 0x61, 0x67, 0x65, 0x00, 0x00, 0xFE, 0x03,
        0x0C, 0x64, 0x69, 0x66, 0x66, 0x69, 0x63, 0x75, 0x6C, 0x74, 0x79, 0x32, 0x00, 0x03, 0xFE, 0x03,
        0x0C, 0x64, 0x69, 0x66, 0x66, 0x69, 0x63, 0x75, 0x6C, 0x74, 0x79, 0x31, 0x00, 0x03, 0xFE, 0x03,
        0x0C, 0x64, 0x69, 0x66, 0x66, 0x69, 0x63, 0x75, 0x6C, 0x74, 0x79, 0x30, 0x00, 0x03, 0xFE, 0xFE,
        0x01, 0x06, 0x73, 0x6F, 0x75, 0x6E, 0x64, 0x00, 0x03, 0x0D, 0x70, 0x6F, 0x6C, 0x69, 0x63, 0x65,
        0x5F, 0x73, 0x69, 0x72, 0x65, 0x6E, 0x00, 0x01, 0xFE, 0x03, 0x0D, 0x73, 0x63, 0x72, 0x65, 0x61,
        0x6D, 0x5F, 0x69, 0x6E, 0x5F, 0x61, 0x6D, 0x00, 0x01, 0xFE, 0x03, 0x0A, 0x62, 0x67, 0x6D, 0x5F,
        0x69, 0x6E, 0x5F, 0x67, 0x6D, 0x00, 0x01, 0xFE, 0x03, 0x08, 0x61, 0x74, 0x74, 0x72, 0x61, 0x63,
        0x74, 0x00, 0x00, 0xFE, 0x03, 0x07, 0x73, 0x65, 0x5F, 0x76, 0x6F, 0x6C, 0x00, 0x14, 0xFE, 0x03,
        0x0A, 0x76, 0x6F, 0x69, 0x63, 0x65, 0x5F, 0x76, 0x6F, 0x6C, 0x00, 0x14, 0xFE, 0x03, 0x08, 0x62,
        0x67, 0x6D, 0x5F, 0x76, 0x6F, 0x6C, 0x00, 0x14, 0xFE, 0x03, 0x07, 0x6F, 0x75, 0x74, 0x70, 0x75,
        0x74, 0x00, 0x00, 0xFE, 0xFE, 0x0B, 0x07, 0x73, 0x6F, 0x66, 0x74, 0x69, 0x64, 0x00, 0x00, 0x00,
        0x00, 0x13, 0x44, 0x34, 0x34, 0x3A, 0x4A, 0x3A, 0x41, 0x3A, 0x42, 0x3A, 0x32, 0x30, 0x30, 0x34,
        0x31, 0x32, 0x32, 0x37, 0x00, 0xFE, 0xFE, 0xFF,
    };
    // Trägt die Sprache und die Optionen des Testmenüs aus dem Launcher ein, einmal je Start; der Rest (Münzen, Netzwerk)
    // bleibt, wie es im Testmenü gewählt wurde.
    // Ein Spiel aus einem Raum des Launchers (TD3_LINK_ID): die Nummer gibt der Gastgeber, nur für diesen Start. Die eigene
    // NETWORK ID kommt zurück, sobald das Spiel network.xml neu geschrieben hat (doClose).
    int g_ownNetworkId = 0;
    void applyRoomNetworkId(const fs::path &p)
    {
        static bool done = false;
        const char *room = std::getenv("TD3_LINK_ID");
        if (p.filename() != "network.xml" || done || !room || !*room)
            return;
        done = true;
        g_ownNetworkId = td3::readNetworkId(p.string());
        td3::writeNetworkId(p.string(), std::clamp(std::atoi(room), 1, 4));
    }

    void applyLanguage(const fs::path &p)
    {
        static bool done = false;
        if (p.filename() != "config.xml" || done)
            return;
        done = true;
        std::vector<uint8_t> data(std::begin(kConfig), std::end(kConfig));
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        if (FILE *f = std::fopen(p.string().c_str(), "rb"))
        {
            data.resize(static_cast<size_t>(fs::file_size(p, ec)));
            data.resize(std::fread(data.data(), 1, data.size(), f));
            std::fclose(f);
        }
        td3::Settings settings;
        settings.load(td3::settingsPath());
        if (!settings.patchGameConfig(data))
        {
            data.assign(std::begin(kConfig), std::end(kConfig)); // leer oder beschädigt
            settings.patchGameConfig(data);
        }
        if (FILE *f = std::fopen(p.string().c_str(), "wb"))
        {
            std::fwrite(data.data(), 1, data.size(), f);
            std::fclose(f);
        }
    }

    // Fehlt eine Speicherdatei (erster Start), legt das Spiel sie sonst erst an, nachdem jemand die Testtaste gedrückt hat.
    void ensureFactoryFile(const fs::path &p)
    {
        struct Factory
        {
            const char *name;
            const uint8_t *data;
            size_t size;
        };
        static constexpr Factory files[] = {
            {"network.xml", td3::kFactoryNetwork, sizeof(td3::kFactoryNetwork)},
            {"bookkeep.xml", td3::kFactoryBookkeeping, sizeof(td3::kFactoryBookkeeping)},
            {"gamedata.xml", td3::kFactoryRanking, sizeof(td3::kFactoryRanking)},
        };
        std::error_code ec;
        for (const Factory &file : files)
        {
            if (p.filename() != file.name || (fs::exists(p, ec) && fs::file_size(p, ec) > 0))
                continue;
            fs::create_directories(p.parent_path(), ec);
            if (FILE *f = std::fopen(p.string().c_str(), "wb"))
            {
                std::fwrite(file.data, 1, file.size, f);
                std::fclose(f);
            }
        }
    }

    int32_t openFile(const char *name, bool write, bool truncate)
    {
        fs::path p;
        if (!hostPath(name, p))
            return -1;
        ensureCalibration(p);
        applyRoomNetworkId(p);
        applyLanguage(p);
        if (!write)
            ensureFactoryFile(p);
        std::error_code ec;
        if (write)
            fs::create_directories(p.parent_path(), ec);
        FILE *f = std::fopen(p.string().c_str(), !write ? "rb" : truncate || !fs::exists(p, ec) ? "w+b" : "r+b");
        // Wie im Original die kleinste freie Nummer: der Dateicache des Spiels verlässt sich darauf
        int32_t fd = -1;
        if (f)
            for (fd = kFirstFile; g_files.count(fd);)
                ++fd;
        std::printf("[td3:file] open %s %s -> %d\n", name, write ? "w" : "r", fd);
        if (f)
            g_files[fd] = {f, false, p.filename() == "system.afs", write && p.filename() == "config.xml", write && p.filename() == "network.xml"};
        return fd;
    }

    FILE *file(int32_t fd)
    {
        const auto it = g_files.find(fd);
        return it == g_files.end() ? nullptr : it->second.f;
    }

    void doClose(R5900Context *ctx)
    {
        const int32_t fd = static_cast<int32_t>(getRegU32(ctx, 4));
        FILE *f = file(fd);
        const bool config = f && g_files[fd].config, network = f && g_files[fd].network;
        if (f)
            std::fclose(f);
        ret(ctx, g_files.erase(fd) ? 0 : -1);
        // Im Testmenü geänderte Optionen gelten auch im Launcher (und umgekehrt trägt applyLanguage sie beim Start ein)
        if (config)
        {
            td3::Settings settings;
            if (settings.load(td3::settingsPath()) && settings.readGameConfig(td3::gameConfigPath()))
                settings.save(td3::settingsPath());
            td3::g_gameConfigChanged = true;
        }
        if (network && g_ownNetworkId)
            td3::writeNetworkId(fs::path(td3::gameConfigPath()).replace_filename("network.xml").string(), g_ownNetworkId);
    }

    // Im englischen Hinweisbild "Please stand by" (sd_notice_e_01) steht unter dem Text noch der japanische in fast schwarzer
    // Farbe. Auf der Röhre des Automaten war das nicht zu sehen; der Farbeintrag (6, 6, 6) wird hier beim Lesen schwarz.
    void fixNoticePicture(uint8_t *data, int64_t start, size_t size)
    {
        constexpr int64_t kEntry = 0x14F58104;
        constexpr uint8_t kLeftover[] = {6, 6, 6, 0x80};
        if (start > kEntry || start + static_cast<int64_t>(size) < kEntry + 4)
            return;
        if (uint8_t *entry = data + (kEntry - start); std::memcmp(entry, kLeftover, sizeof(kLeftover)) == 0)
            std::memset(entry, 0, 3);
    }

    void doRead(uint8_t *rdram, R5900Context *ctx)
    {
        FILE *f = file(static_cast<int32_t>(getRegU32(ctx, 4)));
        const uint32_t a = getRegU32(ctx, 5) & kRamMask, n = getRegU32(ctx, 6);
        if (!f || n > kRamMask + 1 - a)
            return ret(ctx, -1);
        const bool systemData = g_files[static_cast<int32_t>(getRegU32(ctx, 4))].systemData;
        const int64_t start = systemData ? _ftelli64(f) : 0;
        const size_t got = std::fread(rdram + a, 1, n, f);
        if (systemData)
            fixNoticePicture(rdram + a, start, got);
        if (static int traced = 0; std::getenv("TD3_FILES") && traced++ < 400)
            std::printf("[td3:read] fd=%d %u Bytes nach %08x -> %zu\n", static_cast<int>(getRegU32(ctx, 4)), n, a, got);
        ret(ctx, static_cast<int32_t>(g_files[static_cast<int32_t>(getRegU32(ctx, 4))].async ? n : got));
    }

    void doWrite(uint8_t *rdram, R5900Context *ctx)
    {
        FILE *f = file(static_cast<int32_t>(getRegU32(ctx, 4)));
        const uint32_t a = getRegU32(ctx, 5) & kRamMask, n = getRegU32(ctx, 6);
        ret(ctx, !f || n > kRamMask + 1 - a ? -1 : static_cast<int32_t>(std::fwrite(rdram + a, 1, n, f)));
    }

    int64_t doSeek(int32_t fd, int64_t off, int whence)
    {
        FILE *f = file(fd);
        const int64_t pos = f && _fseeki64(f, off, whence) == 0 ? _ftelli64(f) : -1;
        if (static int traced = 0; std::getenv("TD3_FILES") && traced++ < 400)
            std::printf("[td3:seek] fd=%d %lld/%d -> %lld\n", fd, static_cast<long long>(off), whence, static_cast<long long>(pos));
        return pos;
    }

    // SDK-Dateifunktionen: Flags 1 = lesen, 2 = schreiben, 0x400 = kürzen
    void sceOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        const uint32_t fl = getRegU32(ctx, 5);
        const int32_t fd = openFile(str(rdram, getRegU32(ctx, 4)), fl & 2, fl & 0x400);
        if (fd >= 0)
            g_files[fd].async = fl & 0x8000;
        ret(ctx, fd);
    }
    void sceClose(uint8_t *, R5900Context *ctx, PS2Runtime *) { doClose(ctx); }
    void sceRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *) { doRead(rdram, ctx); }
    void sceWrite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *) { doWrite(rdram, ctx); }
    void sceLseek(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        ret(ctx, static_cast<int32_t>(doSeek(static_cast<int32_t>(getRegU32(ctx, 4)),
                                             static_cast<int32_t>(getRegU32(ctx, 5)), static_cast<int>(getRegU32(ctx, 6)))));
    }
    void sceLseek64(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        const int64_t off = static_cast<int64_t>(GPR_U64(ctx, 5));
        setReturnU64(ctx, static_cast<uint64_t>(doSeek(static_cast<int32_t>(getRegU32(ctx, 4)), off, static_cast<int>(getRegU32(ctx, 6)))));
        ctx->pc = getRegU32(ctx, 31);
    }
    // Das Spiel fragt damit nur ab, ob ein Lesevorgang noch läuft; unsere Zugriffe sind sofort fertig.
    void sceIoctl(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        if (const uint32_t a = getRegU32(ctx, 6); a && getRegU32(ctx, 5) == 1)
            std::memset(ptr(rdram, a), 0, 4);
        ret(ctx, 0);
    }

    // AVS-Dateifunktionen: 0 = lesen, Bit 0/1 = schreiben
    void avsOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        const uint32_t fl = getRegU32(ctx, 5);
        const int32_t fd = openFile(str(rdram, getRegU32(ctx, 4)), fl & 3, true);
        ret(ctx, fd < 0 ? 0 : fd); // AVS meldet Fehler mit 0
    }
    void avsSync(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        std::fflush(nullptr);
        ret(ctx, 0);
    }

    // ---- Kernel --------------------------------------------------------------------------------
    // Das SDK wartet über einen Hardware-Timer, den der Scheduler nicht bedient.
    void delayThread(uint8_t *, R5900Context *ctx, PS2Runtime *rt)
    {
        const uint32_t us = getRegU32(ctx, 4);
        ret(ctx, 0);
        rt->eeScheduler().delayCurrent(us);
    }

    // Die Dienstschleife kehrt im Original nie zurück; die Anfragen ruft die Laufzeit selbst auf.
    void rpcLoop(uint8_t *, R5900Context *, PS2Runtime *rt) { rt->eeScheduler().sleepCurrent(); }

    // ---- Log -----------------------------------------------------------------------------------
    std::string format(uint8_t *rdram, R5900Context *ctx, int fmtReg)
    {
        const char *f = str(rdram, getRegU32(ctx, fmtReg));
        int reg = fmtReg + 1;
        uint32_t stack = getRegU32(ctx, 29);
        const auto next = [&]() -> uint64_t
        {
            if (reg <= 11)
            {
                const uint64_t v = GPR_U64(ctx, reg);
                ++reg;
                return v;
            }
            uint64_t v;
            std::memcpy(&v, ptr(rdram, stack), 8);
            stack += 8;
            return v;
        };
        std::string out;
        char buf[256];
        for (; *f && out.size() < 1024; ++f)
        {
            if (*f != '%')
            {
                out += *f;
                continue;
            }
            std::string spec = "%";
            for (++f; *f && std::strchr("-+ #0123456789.*", *f); ++f)
                spec += *f == '*' ? std::to_string(static_cast<int32_t>(next())) : std::string(1, *f);
            bool wide = false;
            for (; *f == 'l' || *f == 'h'; ++f)
                wide |= f[0] == 'l' && f[1] == 'l';
            if (!*f)
                break;
            if (*f == '%')
                out += '%';
            else if (*f == 's')
                std::snprintf(buf, sizeof buf, (spec + 's').c_str(), str(rdram, static_cast<uint32_t>(next()))), out += buf;
            else if (std::strchr("fgeE", *f))
            {
                double d;
                const uint64_t v = next();
                std::memcpy(&d, &v, 8);
                std::snprintf(buf, sizeof buf, (spec + *f).c_str(), d), out += buf;
            }
            else if (std::strchr("diuxXcp", *f))
            {
                const uint64_t v = next();
                const bool sign = *f == 'd' || *f == 'i';
                const char c = *f == 'p' ? 'x' : *f;
                if (c == 'c')
                    out += static_cast<char>(v);
                else
                    std::snprintf(buf, sizeof buf, (spec + "ll" + c).c_str(), wide ? static_cast<long long>(v) : sign ? static_cast<long long>(static_cast<int32_t>(v)) : static_cast<long long>(static_cast<uint32_t>(v))), out += buf;
            }
        }
        while (!out.empty() && out.back() == '\n')
            out.pop_back();
        return out;
    }

    template <char Level>
    void avsLog(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        std::printf("[td3:%c] %s: %s\n", Level, str(rdram, getRegU32(ctx, 4)), format(rdram, ctx, 5).c_str());
        ret(ctx, 0);
    }

    void guestPrintf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        std::printf("[td3] %s\n", format(rdram, ctx, 4).c_str());
        ret(ctx, 0);
    }

    // Abbruch durch das Spiel: Meldung zeigen und den Thread anhalten.
    void fatalLog(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        std::printf("[td3:F] %s: %s (ra=%08x)\n", str(rdram, getRegU32(ctx, 4)), format(rdram, ctx, 5).c_str(), getRegU32(ctx, 31));
        ctx->pc = 0x11f7d0; // Endlosschleife des Originals
    }
    void assertFailed(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        std::printf("[td3:F] assert %s / %s / %d (ra=%08x)\n", str(rdram, getRegU32(ctx, 4)), str(rdram, getRegU32(ctx, 5)), static_cast<int>(getRegU32(ctx, 6)), getRegU32(ctx, 31));
        ctx->pc = 0x11f7d0;
    }

    // TD3_THREADS=1 zeigt alle 5 s, wo jeder Thread des Spiels steht.
    void startThreadMonitor(PS2Runtime &rt)
    {
        if (!std::getenv("TD3_THREADS"))
            return;
        std::thread([&rt]
        {
            for (;;)
            {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                const auto snap = rt.eeScheduler().snapshot();
                // TD3_PEEK=446f00,4a5ea0 zeigt je 16 Worte Speicher
                if (const char *peek = std::getenv("TD3_PEEK"))
                    for (char *end = nullptr; *peek; peek = *end ? end + 1 : end)
                    {
                        const uint32_t a = std::strtoul(peek, &end, 16);
                        std::printf("  [%08x]", a);
                        for (uint32_t i = 0; i < 16; ++i)
                        {
                            uint32_t v;
                            std::memcpy(&v, rt.memory().getRDRAM() + ((a + i * 4) & kRamMask), 4);
                            std::printf(" %x", v);
                        }
                        std::printf("\n");
                    }
                const auto iop = rt.iopDebugSnapshot();
                std::printf("[td3:threads] laufend %d, EE-Takte %llu, IOP-Takte %llu, IOP-Threads %u, IOP-Dienste %u\n", snap.runningThreadId,
                            static_cast<unsigned long long>(snap.eeCycle), static_cast<unsigned long long>(iop.emulatorCycles), iop.emulatorThreads, iop.emulatorRpcServers);
                for (const auto &t : snap.threads)
                    std::printf("  #%d pc=%08x ra=%08x prio=%d status=%d wartet=%d/%d\n", t.id, t.pc, t.ra, t.currentPriority, static_cast<int>(t.status), static_cast<int>(t.waitReason), t.waitId);
                for (const auto &t : snap.threads)
                {
                    // Rücksprungadressen auf dem Stack: Werte direkt hinter einem jal/jalr
                    std::printf("  #%d Stack:", t.id);
                    const uint8_t *ram = rt.memory().getRDRAM();
                    const auto word = [ram](uint32_t a) { uint32_t v; std::memcpy(&v, ram + (a & kRamMask & ~3u), 4); return v; };
                    for (uint32_t a = t.sp & ~3u, n = 0; n < 14 && a < (t.sp & ~3u) + 0x1000; a += 4)
                        if (const uint32_t v = word(a); v >= 0x100000 && v < 0x421100 && !(v & 3))
                            if (const uint32_t op = word(v - 8); op >> 26 == 3 || (op & 0xfc00003f) == 9)
                                std::printf(" %x", v), ++n;
                    std::printf("\n");
                }
            }
        }).detach();
    }

    // ---- Netzwerk (Verbund mehrerer Automaten) ----------------------------------------------------
    // Das Spiel schickt Rundrufe an 192.168.10.255 und antwortet dem Absender direkt; es zählt auch seine eigenen,
    // vom Netz zurückkommenden Rundrufe als Teilnehmer, ohne sie wartet es vor dem Rennen endlos. Die eigenen Pakete
    // bleiben hier, die für andere Automaten gehen über td3_link (Launcher, Network / Link), Absender 192.168.10.<ID>.
    constexpr uint32_t kNetReceive = 0x1048c0;
    constexpr uint8_t kBroadcastIp[4] = {192, 168, 10, 255};
    std::deque<td3::LinkPacket> g_netPackets; // eigene Pakete an sich selbst
    uint32_t g_netTimeoutMs = 10;
    bool g_netWaited = false;

    // (Art, Ziel, Länge): 1 = MAC-Adresse, 2 = Rundrufadresse
    void netInfo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        const bool mac = getRegU32(ctx, 4) == 1;
        const uint8_t macAddress[6] = {0x00, 0x04, 0x1f, 0x00, 0x00, td3::linkOwnId()}; // je Automat eine eigene
        std::memcpy(ptr(rdram, getRegU32(ctx, 5)), mac ? macAddress : kBroadcastIp, mac ? sizeof(macAddress) : sizeof(kBroadcastIp));
        ret(ctx, 0);
    }
    void netOpen(uint8_t *, R5900Context *ctx, PS2Runtime *) { ret(ctx, 1); }
    void netSetTimeout(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        g_netTimeoutMs = std::max(getRegU32(ctx, 5), 1u);
        ret(ctx, 0);
    }

    // (Handle, Daten, Länge, IP, Port); die IP als Wert, das letzte Byte ist die NETWORK ID oder 255
    void netSend(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        const uint8_t *data = ptr(rdram, getRegU32(ctx, 5));
        const uint32_t size = getRegU32(ctx, 6);
        const uint8_t to = static_cast<uint8_t>(getRegU32(ctx, 7) >> 24), own = td3::linkOwnId();
        if ((to == 255 || to == own) && g_netPackets.size() < 64)
            g_netPackets.push_back({std::vector<uint8_t>(data, data + size), own});
        if (to != own)
            td3::linkSend(data, size, to);
        ret(ctx, static_cast<int32_t>(size));
    }

    // (Handle, Puffer, Größe, Absender-IP, Absender-Port). Läuft die Wartezeit ab, meldet das Original
    // 0x80080006; der Aufrufer erledigt danach im selben Thread das Senden.
    void netReceive(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
    {
        td3::LinkPacket packet;
        bool got = !g_netPackets.empty();
        if (got)
        {
            packet = std::move(g_netPackets.front());
            g_netPackets.pop_front();
        }
        else
            got = td3::linkReceive(packet);
        if (!got && !std::exchange(g_netWaited, true))
        {
            ctx->pc = kNetReceive; // danach erneut nachsehen
            rt->eeScheduler().delayCurrent(g_netTimeoutMs * 1000u);
            return;
        }
        g_netWaited = false;
        if (!got)
            return ret(ctx, static_cast<int32_t>(0x80080006u));
        const uint32_t size = std::min<uint32_t>(static_cast<uint32_t>(packet.data.size()), getRegU32(ctx, 6));
        std::memcpy(ptr(rdram, getRegU32(ctx, 5)), packet.data.data(), size);
        if (const uint32_t ip = getRegU32(ctx, 7))
        {
            const uint8_t sender[4] = {192, 168, 10, packet.from};
            std::memcpy(ptr(rdram, ip), sender, sizeof(sender));
        }
        ret(ctx, static_cast<int32_t>(size));
    }

    // ---- Lenkradmotor --------------------------------------------------------------------------
    // Hier gibt das Spiel seine berechnete Kraft an den Ein-/Ausgabe-Thread. Der schickt sie nicht ab, solange der
    // DIP-Schalter der Kalibrierung gesetzt ist (td3_io.cpp), deshalb geht sie von hier direkt an das Lenkrad.
    void wheelForceSet(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        const int torque = static_cast<int8_t>(getRegU32(ctx, 4));
        const int shake = static_cast<uint8_t>(getRegU32(ctx, 5)), period = static_cast<uint8_t>(getRegU32(ctx, 6));
        const int damping = static_cast<uint8_t>(getRegU32(ctx, 7));
        static const bool log = std::getenv("TD3_FORCE") != nullptr;
        if (log)
            std::printf("[td3:force] %lld %d %d %d %d\n", static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count() / 1000000), torque, shake, period, damping);
        td3::setWheelForce(torque, shake, period, damping);
        ret(ctx, 0);
    }

    // ---- Gurt ----------------------------------------------------------------------------------
    // Fragt den Gurt ab. Mit dem DIP-Schalter der Kalibrierung (td3_io.cpp) meldet das Original ihn immer als offen.
    void beltPoll(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        constexpr uint32_t kFastened = 0x1EB79DC; // dahinter Fehler, Zähler und Abfragestand
        const int32_t state[4] = {td3::beltFastened() ? 1 : 0, 0, 0, 0};
        std::memcpy(ptr(rdram, kFastened), state, sizeof(state));
        ret(ctx, 0);
    }

    // ---- Sonne ---------------------------------------------------------------------------------
    // Blickt man in die freie Sonne, zeichnet das Spiel eine Linsenblende aus 17 Lichtflecken und darüber eine helle Fläche
    // über das ganze Bild. Die Deckkraft der Flecken steht in einer festen Tabelle, die der Fläche bei der Sonne.
    std::atomic<int> g_sunGlare{100};
    PS2Runtime::RecompiledFunction g_drawFleck = nullptr, g_drawDazzle = nullptr;

    struct Opacity
    {
        float original = 0.0f, written = 0.0f;

        void scale(uint8_t *at)
        {
            float now;
            std::memcpy(&now, at, 4);
            if (now != written) // vom Spiel (neu) gesetzt
                original = now;
            written = original * static_cast<float>(g_sunGlare.load()) * 0.01f;
            std::memcpy(at, &written, 4);
        }
    };

    void drawFleck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
    {
        constexpr uint32_t kFlecks = 0x4811D0, kFleckSize = 32, kOpacity = 0x1C, kFleckOfTask = 0x560;
        static Opacity flecks[17];
        uint32_t i;
        std::memcpy(&i, ptr(rdram, getRegU32(ctx, 4) + kFleckOfTask), 4);
        if (i < std::size(flecks))
            flecks[i].scale(ptr(rdram, kFlecks + i * kFleckSize + kOpacity));
        g_drawFleck(rdram, ctx, rt);
    }

    void drawDazzle(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
    {
        constexpr uint32_t kSunOfTask = 0x560, kOpacity = 0x4C;
        static Opacity dazzle;
        uint32_t sun;
        std::memcpy(&sun, ptr(rdram, getRegU32(ctx, 4) + kSunOfTask), 4);
        if (sun)
            dazzle.scale(ptr(rdram, sun + kOpacity));
        g_drawDazzle(rdram, ctx, rt);
    }

    // ---- P2IO ----------------------------------------------------------------------------------
    void p2ioInit(uint8_t *, R5900Context *ctx, PS2Runtime *) { ret(ctx, 0); }

    // (client, Befehl, Eingabe[0xC0], Ausgabe[0xC0], Sendepuffer, Länge, Empfangspuffer)
    void p2ioCall(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        const auto opt = [&](int r) { const uint32_t a = getRegU32(ctx, r); return a ? ptr(rdram, a) : nullptr; };
        ret(ctx, td3::p2ioCommand(getRegU32(ctx, 5), opt(6), opt(7), opt(8), getRegU32(ctx, 9), opt(10)));
    }

    // Die Originalmodule für den Ton, in der Reihenfolge des Automaten. Laufen im IOP-Interpreter.
    void loadSoundModules(PS2Runtime &rt)
    {
        for (const char *name : {"libsd", "cri_adxi", "korgivag"})
        {
            const auto r = rt.loadIopModule(std::string("host:iop/") + name + ".irx");
            std::printf("[td3:iop] %s id=%d start=%d\n", name, r.moduleId, r.startResult);
        }
    }

    constexpr uint32_t kEntry = 0x2ff000; // Startcode aus tools/make_elf.py
    PS2Runtime::RecompiledFunction g_entry = nullptr;

    // Der Scheduler setzt den IOP beim Start zurück, deshalb werden die Module erst hier geladen.
    void entry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt)
    {
        static bool loaded = false;
        if (!loaded)
        {
            loadSoundModules(*rt);
            // Der Automat startet RPC im Systemteil. Geschähe das erst später im Spiel, vergäße die
            // Laufzeit dabei die schon gebundenen Tonmodule.
            ps2_syscalls::SifInitRpc(rdram, ctx, rt);
        }
        loaded = true;
        g_entry(rdram, ctx, rt);
    }

    void apply(PS2Runtime &rt)
    {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        // Lädt das Spiel ein Streckenstück oder baut es ein neues Auto auf (Polizei), rechnet es rund sieben Bilder
        // PS2-Zeit am Stück. So passt das in ein Bild. Bildtakt, Zeitgeber und Ton laufen unverändert.
        rt.eeScheduler().setGuestSpeed(8);
        g_entry = rt.lookupFunction(kEntry);
        rt.replaceFunction(kEntry, entry);
        startThreadMonitor(rt);
        td3::installTraffic(rt);
        rt.replaceFunction(0x169118, delayThread);
        rt.replaceFunction(0x16c4a0, rpcLoop);
        rt.replaceFunction(0x180cc0, guestPrintf);
        rt.replaceFunction(0x16d1f0, sceOpen);
        rt.replaceFunction(0x16d480, sceClose);
        rt.replaceFunction(0x16d5f8, sceLseek);
        rt.replaceFunction(0x16f858, sceLseek64);
        rt.replaceFunction(0x16d838, sceRead);
        rt.replaceFunction(0x16daa8, sceWrite);
        rt.replaceFunction(0x16dd68, sceIoctl);

        rt.replaceFunction(0x11e150, avsOpen);
        rt.replaceFunction(0x11e2e8, sceClose);
        rt.replaceFunction(0x11e3a0, sceRead);
        rt.replaceFunction(0x11e4c0, sceWrite);
        rt.replaceFunction(0x11e5e0, sceLseek);
        rt.replaceFunction(0x11e810, avsSync);
        rt.replaceFunction(0x11f270, avsSync);
        rt.replaceFunction(0x11f740, assertFailed);
        rt.replaceFunction(0x11f770, fatalLog);
        rt.replaceFunction(0x11f7f0, avsLog<'M'>);
        rt.replaceFunction(0x11f858, avsLog<'W'>);
        rt.replaceFunction(0x11f8c0, avsLog<'I'>);

        rt.replaceFunction(0x103ed0, netInfo);
        rt.replaceFunction(0x104028, netOpen);
        rt.replaceFunction(0x104178, netSetTimeout);
        rt.replaceFunction(0x1047a0, netSend);
        rt.replaceFunction(kNetReceive, netReceive);

        rt.replaceFunction(0x38ba40, wheelForceSet);
        rt.replaceFunction(0x379600, beltPoll);
        g_drawFleck = rt.lookupFunction(0x3e57a0);
        rt.replaceFunction(0x3e57a0, drawFleck);
        g_drawDazzle = rt.lookupFunction(0x3e5ca0);
        rt.replaceFunction(0x3e5ca0, drawDazzle);
        rt.replaceFunction(0x301f98, p2ioInit);
        rt.replaceFunction(0x301c40, p2ioCall);
    }
}

void td3::setSunGlare(int percent) { g_sunGlare = percent; }

PS2_REGISTER_GAME_OVERRIDE("Thrill Drive 3", "td3.elf", kEntry, 0, apply)
