// Neustart aus dem Menü: das Programm beendet sich und läuft von vorn an.
#pragma once

namespace td3
{
    // Endet das Spiel mit diesem Wert, startet der Launcher es neu. Nur, wenn er auf das Ende wartet (TD3_WAITED), weil
    // er die Leitung eines öffentlichen Raums hält.
    constexpr int kRestartCode = 75;

    void restartAsk();       // nach dem Ende neu starten
    void restartNow();       // ganz am Ende des Programms: startet neu, falls gewünscht
    void restartWaitOld();   // ganz am Anfang: wartet, bis das alte Programm Anschlüsse, Lenkrad und Dateien freigibt
}
