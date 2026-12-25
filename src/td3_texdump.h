// Thrill Drive 3: alle Texturen der Spieldaten auf einmal exportieren, ohne zu spielen.
//
// Liest die AFS-Archive unter data/game/data und schreibt jede Textur als tex_<Hash>.png nach textures/dump, unter dem Namen,
// den das Spiel ihr beim Zeichnen gibt (td3_textures.cpp). Die Filme des Spiels sind Folgen von Texturen und kommen nach
// textures/dump/video/<film>, mit frames.txt für die Reihenfolge. Läuft in einem eigenen Thread, im Launcher wie im Spiel.
#pragma once

#include <string>

namespace td3
{
    struct TextureDumpState
    {
        bool running = false;
        bool finished = false;
        int textures = 0; // bisher gefundene verschiedene Texturen
        std::string message; // Ergebnis oder Fehler
    };

    void textureDumpStart();
    TextureDumpState textureDumpState();
}
