// Recomp Achievements (RecompLauncher): meldet dem Launcher, was im Spiel geschieht, und lässt ihn den Speicher des
// Automaten lesen (für Regeln, die dort gepflegt werden). Ohne RecompLauncher tut jeder Aufruf nichts.
#pragma once
#include "td3_link.h"
#include "td3_telemetry.h"
#include <cstdint>

namespace td3
{
    void achievementsInit(uint8_t *rdram);
    // Einmal je Bild. players: Automaten im Verbund einschließlich dieses (1: allein)
    void achievementsFrame(LinkPhase phase, int players, const Telemetry &car);
    // Ob die Fahrdaten gebraucht werden (nur dann liest der Aufrufer sie eigens)
    bool achievementsActive();
    void achievementsShutdown();
}
