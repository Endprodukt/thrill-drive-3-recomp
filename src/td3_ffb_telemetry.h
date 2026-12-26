#pragma once

#include "td3_telemetry.h"

// Force feedback aus dem Zustand des Autos (Telemetrie) statt nur der Kraft des Automaten, nach dem Vorbild des
// "Modern"-Force-Feedbacks im MidV Recomp: Rückstellkraft der Vorderräder nach Geschwindigkeit und Querkraft,
// Gegenlenken im Drift, leichteres Lenkrad bei Traktionsverlust, Motor, Drehzahlbegrenzer, Schaltruck, Stöße von
// Wänden und anderen Autos (mit ihrer Seite), Bodenwellen und Untergrund aus der Federung, Landungen, Bremsrubbeln und
// Widerstand im Stand. Reine Logik ohne Gerät: frame() einmal je Bild, step() im Kraft-Thread (einige hundert Hz).
//
// Vorzeichen wie die Kraft des Spiels: positiv drückt das Lenkrad nach rechts; steer ist -1 links .. +1 rechts.
namespace td3
{
    struct FfbTelemetryConfig
    {
        // alle 0..2 (1 = die vorgesehene Stärke)
        float master = 1, aligning = 1, cornering = 1, slip = 1, traction = 1, damping = 1, standstill = 1;
        float engine = 1, rev = 1, shift = 1, collision = 1, contact = 1, wall = 1, surface = 1, bump = 1, brake = 1;
        float menu = 1;    // die Kraft des Spiels außerhalb eines Rennens (Menüs, Vorführung, Ergebnis)
        float notches = 1; // Klicks beim Wechsel der Auswahl in den Menüs (an die Menütöne gekoppelt)
    };

    class FfbTelemetry
    {
    public:
        void configure(const FfbTelemetryConfig &c) { m_c = c; }
        // jedes Bild: der Zustand, die Zeit (Sekunden), die Lenkradstellung
        void frame(const Telemetry &t, double now, float steer);
        // dt Sekunden weiter; die Kraft -1..1, ohne das Schütteln nach einem Unfall
        float step(float dt);
        // dieses Schütteln, -1..1: das Lenkrad gibt es kräftiger aus als den Rest, auch bei kleiner Gesamtstärke
        float crash() const { return m_crash; }
        // 0..1 Dämpfung für den Dämpfereffekt des Lenkrads
        float damper() const { return m_damper; }
        // 0..1 die Stärke der Vibration (für Pads)
        float vibration() const { return m_vibration; }
        bool active() const { return m_valid || kickLeft() > 0; } // ein Unfall schüttelt zu Ende, auch wenn das Rennen damit endet
        // die Stärke der Klicks bei Menütönen außerhalb eines Rennens (0..4)
        float clicks() const { return m_c.notches * m_c.master; }

    private:
        struct Jolt
        {
            float amp = 0, hz = 20, phase = 0, decay = 10;
        };
        void jolt(float amp, float hz, float decay);
        float noise();
        // 1, solange das Lenkrad nach einem Stoß noch hin und her schlägt
        float kickLeft() const { return m_kickTime < m_kickLength ? 1.0f : 0.0f; }

        FfbTelemetryConfig m_c;
        bool m_valid = false, m_havePrev = false, m_frozen = false; // m_frozen: das Spiel hält das Auto an (Unfall)
        float m_steer = 0;
        // der letzte Physikschritt des Spiels (30 je Sekunde; dazwischen stehen die Werte)
        double m_stepTime = 0;
        float m_pos[3]{}, m_vel[2]{}, m_prevSpeed = 0, m_heading = 0, m_susp = 0, m_dsusp = 0;
        int m_gear = 0, m_contact = 0, m_still = 0; // m_still: Bilder, in denen das fahrende Auto auf der Stelle steht
        // was step() glättet oder ausklingen lässt
        float m_speedN = 0, m_slipTarget = 0, m_slip = 0, m_latTarget = 0, m_lat = 0, m_light = 0, m_lightTarget = 0;
        float m_crash = 0;
        float m_since = 0; // Sekunden, seit das Auto gefunden ist
        double m_lostAt = -1, m_quietUntil = 0; // seit wann es fehlt (-1: es ist da); bis wann nach einem Sprung kein Stoß zählt
        float m_kick = 0, m_kickTime = 1, m_kickLength = 0, m_hold = 0, m_holdTarget = 0, m_shift = 0, m_shiftSign = 1;
        float m_revs = 0, m_revPush = 0, m_revPushTarget = 0;
        float m_rough = 0, m_roughTarget = 0, m_engineAmp = 0, m_engine = 0, m_engineHz = 30, m_limiter = 0, m_limit = 0, m_brakeAmp = 0, m_spin = 0;
        double m_phEngine = 0, m_phRough = 0, m_phLimit = 0, m_phBrake = 0, m_phSpin = 0;
        float m_wallTime = 0;
        bool m_wallHit = false; // die letzte Berührung war eine Wand
        Jolt m_jolts[6];
        int m_nextJolt = 0;
        float m_damper = 0, m_vibration = 0;
        unsigned m_seed = 0x2545F491u;
    };
}
