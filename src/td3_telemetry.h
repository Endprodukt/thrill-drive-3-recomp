#pragma once

#include <cstdint>

// Der Zustand des eigenen Autos aus dem Speicher des Spiels, für das Telemetrie-Force-Feedback. Das Spiel legt das Auto
// im Heap ab (bei jedem Rennen neu); gefunden wird es über die feste Tachoanzeige: dort stehen die angezeigte
// Geschwindigkeit und der Gang, und im Auto dieselben Werte im festen Abstand (gemessen am 20./21. Dezember 2026).
namespace td3
{
    struct Telemetry
    {
        bool valid = false;   // in einem Rennen, das Auto gefunden
        float speed = 0;      // km/h
        int rpm = 0;          // Umdrehungen je Minute
        float revs = 0;       // 0..1 (am Begrenzer 1)
        int gear = 0;         // 1.. (Automatik wie Schaltung)
        float throttle = 0;   // 0..1
        float heading = 0;    // Grad, die Richtung, in die das Auto zeigt
        float position[3]{};  // Weltkoordinaten
        float direction[2]{}; // die Richtung des Autos in der Ebene (x, z), Länge 1, nach hinten zeigend
        float brake = 0;      // 0..1
        bool skid = false;    // das Spiel lässt die Reifen rutschen (Drift, Schleudern)
        int contact = 0;      // Berührung in diesem Bild: 2 Wand, 4 ein anderes Fahrzeug, 8 ein harter Schlag (Bits, auch zusammen)
        float suspension[5]{}; // das Ein- und Ausfedern des Aufbaus (ruhig um -0.15; Bodenwellen, Bordsteine, Sprünge)
        uint32_t base = 0;    // die Adresse des Gangs im Auto (0: nicht gefunden)
    };

    // Jedes Bild: sucht das Auto, solange es nicht gefunden ist (höchstens zweimal je Sekunde), sonst liest es es
    Telemetry readTelemetry(uint8_t *rdram, double now);
}
