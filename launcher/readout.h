// Holt die Programmdateien (td3.elf und drei Tonmodule). Sie stehen nur verschlüsselt auf der Festplatte; einmal, beim
// ersten Start, läuft der Automat des Nutzers deshalb unsichtbar im mitgelieferten PCSX2-Fork, und wir lesen sie aus dessen Speicher.
#pragma once

#include "disc.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace td3
{
    // Was der Fork außer dem Festplattenabbild braucht. Nichts davon liegt dem Paket bei.
    struct MachineFiles
    {
        std::map<std::string, std::vector<uint8_t>> found; // Dateiname in Kleinbuchstaben -> Inhalt

        // Sucht lose Dateien und ZIP-Dateien ab, wie MAME sie ablegt.
        void search(const std::filesystem::path &folder, bool subfolders);
        // Die fehlenden Dateien, für Menschen; leer: alles da
        std::string missing() const;
    };

    // Leerer Rückgabewert: fertig, sonst der Grund für den Abbruch (englisch). work ist ein Ordner, der danach wieder verschwindet;
    // package: die eine Datei des Pakets mit dem Fork (ein ZIP), die für den Lauf dorthin ausgepackt wird.
    std::string readProgramFiles(const std::filesystem::path &chd, const MachineFiles &machine, const std::filesystem::path &package,
                                 const std::filesystem::path &work, const std::filesystem::path &elf, InstallProgress &progress);
}
