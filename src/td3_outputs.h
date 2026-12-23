#pragma once

#include <string>

namespace td3
{
    // Lampen des Automaten und der Lenkradmotor für Lampenprogramme, so wie MAME sie ausgibt (wie im MidV Recomp):
    //  Windows  ein unsichtbares Fenster "MAMEOutput" mit den Nachrichten MAMEOutputStart/Stop/UpdateState/Register/
    //           Unregister/GetIDString (Namen über WM_COPYDATA), für MameHooker
    //  Netzwerk TCP (Vorgabe 8000), je Änderung eine Zeile "name = wert\r", eröffnet mit "mame_start = <spiel>\r",
    //           für Hook Of The Reaper
    // Die Namen sind die des LAMP CHECK im Testmenü.
    enum class Output
    {
        Start,      // P2IO-Befehl 0x0D, Nummer 1
        Left,       // 0x0E, Nummer 0
        Right,      // 0x0E, Nummer 1
        WheelMotor, // Drehmoment des letzten Kraftbefehls, -127..127 (positiv nach rechts)
        Count,
    };
    const char *outputName(Output output);

    // mode: 0 aus, 1 Windows, 2 Netzwerk. false: aus oder nicht zu öffnen (Port belegt).
    bool startOutputs(int mode, int port, const std::string &gameName);
    void stopOutputs();
    void setOutput(Output output, long value);
}
