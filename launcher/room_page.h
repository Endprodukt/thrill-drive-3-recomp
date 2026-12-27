#pragma once

#include "td3_menu.h"

namespace launcher
{
    // Die Räume auf der Seite Network / Link (Menu::roomPage)
    void drawRoomPage(td3::Menu &menu, float scale);
    // Jedes Bild: true, wenn der Gastgeber des Raums das Spiel gestartet hat (die Verbindung steht dann in der Umgebung)
    bool roomTick(const td3::Settings &settings);
    // Das Spiel eines öffentlichen Raums läuft über die Leitung dieses Launchers (td3_tunnel.h): er bleibt, bis es endet
    bool roomHoldsLine();
    void roomEnd(); // der Launcher endet: der Raum verschwindet von der Liste, die Leitung wird abgemeldet
}
