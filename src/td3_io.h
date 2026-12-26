#pragma once

#include <cstdint>

namespace td3
{
    // Was der Spieler tut; das Fenster meldet es jedes Bild, das Spiel fragt es über die Platine ab.
    struct CabinetState
    {
        bool coin = false, start = false, service = false, test = false, belt = false, gearUp = false, gearDown = false;
        float steer = 0, accel = 0, brake = 0; // -1 links .. +1 rechts, 0..1
        bool beltAlways = false; // Gurt immer angelegt, die Taste tut nichts
    };
    void setCabinetState(const CabinetState &state);
    bool beltFastened();
    void setSunGlare(int percent); // Linsenblende des Spiels (td3_overrides.cpp)

    // Kraftbefehl des Spiels ans Lenkrad (0x0120): Drehmoment (positiv nach rechts), Stärke und Dauer der Vibration,
    // Dämpfung. ageMs: wie lange der letzte Befehl her ist.
    struct WheelForce
    {
        int torque = 0, shake = 0, period = 0, damping = 0;
        int64_t ageMs = INT64_MAX;
    };
    void setWheelForce(int torque, int shake, int period, int damping);
    WheelForce wheelForce();

    // P2IO-Befehl des Spiels. in/out sind je 0xC0 Bytes groß; tx/rx sind optional. Ergebnis 0 = ok.
    int32_t p2ioCommand(uint32_t cmd, const uint8_t *in, uint8_t *out, const uint8_t *tx, uint32_t size, uint8_t *rx);
}
