// Holt die Spieldaten aus dem Festplattenabbild des Nutzers (CHD von MAME, Version 5).
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>

namespace td3
{
    struct InstallProgress
    {
        std::atomic<uint64_t> done{0}, total{0}; // Bytes
        std::atomic<bool> cancel{false};
        std::atomic<int> stage{0}; // 0 Spieldaten, 1 Programmdateien
    };

    // Reicht alle Blöcke der Platte weiter, die nicht leer sind. Liefert ihre Größe in Bytes; Fehler kommen als std::runtime_error.
    uint64_t expandDisk(const std::filesystem::path &chd, InstallProgress &progress, const std::function<void(uint64_t, const uint8_t *, size_t)> &sink);

    // Entpackt die Spielpartition nach target. Leerer Rückgabewert: fertig, sonst der Grund für den Abbruch (englisch).
    std::string installGameData(const std::filesystem::path &chd, const std::filesystem::path &target, InstallProgress &progress);
}
