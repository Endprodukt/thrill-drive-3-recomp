#include "td3_telemetry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace td3
{
    namespace
    {
        // die Tachoanzeige des Spiels (fest): angezeigte km/h, Gang ab 0
        constexpr uint32_t kHudSpeed = 0x4a06b8, kHudGear = 0x4a06bc;
        // 1, solange ein Rennen läuft (vom Aufstellen bis zum Ende), sonst 0: danach bleibt das Auto im Speicher stehen, in
        // Ergebnis, Menüs und Vorführung darf das Modell es nicht mehr spüren lassen
        constexpr uint32_t kRacing = 0x4a06b0;
        // 0 im Testmenü (sonst 4 oder 8): wird es mitten im Rennen geöffnet, bleiben kRacing und das Auto, wie sie waren,
        // kRacing auch nach der Rückkehr ins Spiel; readTelemetry setzt es dann zurück wie nach dem Start
        constexpr uint32_t kGameMode = 0x45bc30;
        // im Auto, vom Gang aus
        constexpr int32_t kSpeed = -0x5b4, kHeading = -0x5a4, kPosition = -0x2d0, kRevs = -0x78, kRpm = -0x6c, kThrottle = -0x64;
        constexpr int32_t kDirection = -0x550, kBrake = -0x5c, kSkid = -0x48c, kContact = -0x400, kSuspension = -0x230;
        constexpr uint32_t kHeapFrom = 0x1000000, kHeapTo = 0x1ff0000;

        // Hier lag das Auto in allen Testrennen; es und die zuletzt gefundene Stelle werden zuerst geprüft, auch im Stand
        constexpr uint32_t kUsualBase = 0x1ec6ab0;
        uint32_t g_base = 0, g_last = kUsualBase;
        // Die Suche läuft über 16 Bilder verteilt (ein Lauf über alles kostet etwa 6 ms, eins davon 0.4 ms)
        constexpr uint32_t kSlice = (kHeapTo - kHeapFrom) / 16;
        uint32_t g_scan = kHeapFrom, g_candidate = 0;
        int g_matches = 0;
        double g_nextSearch = 0;

        template <typename T> T at(const uint8_t *rdram, uint32_t a)
        {
            T v;
            std::memcpy(&v, rdram + a, sizeof(T));
            return v;
        }

        bool fits(const uint8_t *rdram, uint32_t g, int hudSpeed, uint32_t hudGear)
        {
            if (at<uint32_t>(rdram, g) != hudGear)
                return false;
            const float speed = at<float>(rdram, g + kSpeed);
            const int32_t rpm = at<int32_t>(rdram, g + kRpm);
            const float revs = at<float>(rdram, g + kRevs);
            if (!std::isfinite(speed) || std::fabs(speed - static_cast<float>(hudSpeed)) >= 6.0f || rpm < 0 || rpm >= 20000 || !(revs >= 0 && revs <= 1.5f))
                return false;
            // ein Auto auf der Strecke: die Richtung ist ein Einheitsvektor, die Position nicht der Ursprung
            const float dx = at<float>(rdram, g + kDirection), dz = at<float>(rdram, g + kDirection + 8);
            const float px = at<float>(rdram, g + kPosition), pz = at<float>(rdram, g + kPosition + 8);
            const float length = dx * dx + dz * dz;
            return length > 0.96f && length < 1.04f && std::isfinite(px) && std::isfinite(pz) && (px != 0 || pz != 0);
        }

        void found(uint32_t base, double now)
        {
            if (base != g_base)
            {
                if (base)
                    std::printf("[td3:telemetry] car found at 0x%x (%.1f s)\n", base, now);
                else
                    std::printf("[td3:telemetry] car lost (%.1f s)\n", now);
                std::fflush(stdout);
            }
            g_base = base;
            if (base)
                g_last = base;
        }
    }

    Telemetry readTelemetry(uint8_t *rdram, double now)
    {
        Telemetry t;
        if (at<uint32_t>(rdram, kGameMode) == 0 && at<uint32_t>(rdram, kRacing) != 0)
            std::memset(rdram + kRacing, 0, sizeof(uint32_t));
        const int hudSpeed = at<int32_t>(rdram, kHudSpeed);
        const uint32_t hudGear = at<uint32_t>(rdram, kHudGear);
        if (at<uint32_t>(rdram, kRacing) != 1 || hudSpeed < 0 || hudSpeed > 999 || hudGear > 7)
        {
            found(0, now);
            return t;
        }
        if (g_base && !fits(rdram, g_base, hudSpeed, hudGear))
            found(0, now);
        if (!g_base && fits(rdram, g_last, hudSpeed, hudGear))
            found(g_last, now);
        else if (!g_base && g_last != kUsualBase && fits(rdram, kUsualBase, hudSpeed, hudGear))
            found(kUsualBase, now);
        if (!g_base)
        {
            // sonst die Suche: erst ab etwas Fahrt eindeutig, still stehend passen zu viele Stellen
            if (hudSpeed < 15 || now < g_nextSearch)
                return t;
            const uint32_t end = std::min(g_scan + kSlice, kHeapTo);
            for (uint32_t g = g_scan; g < end; g += 4)
                if (fits(rdram, g, hudSpeed, hudGear) && ++g_matches == 1)
                    g_candidate = g;
            g_scan = end;
            if (g_scan < kHeapTo)
                return t;
            // ein Lauf ist durch: genau eine Stelle, und sie passt noch
            const bool one = g_matches == 1 && fits(rdram, g_candidate, hudSpeed, hudGear);
            g_scan = kHeapFrom;
            g_matches = 0;
            if (!one)
            {
                g_nextSearch = now + 0.5;
                return t;
            }
            found(g_candidate, now);
        }
        t.valid = true;
        t.base = g_base;
        t.speed = at<float>(rdram, g_base + kSpeed);
        t.rpm = at<int32_t>(rdram, g_base + kRpm);
        t.revs = at<float>(rdram, g_base + kRevs);
        t.gear = static_cast<int>(hudGear) + 1;
        t.throttle = at<float>(rdram, g_base + kThrottle);
        t.heading = at<float>(rdram, g_base + kHeading);
        for (int i = 0; i < 3; ++i)
            t.position[i] = at<float>(rdram, g_base + kPosition + 4 * i);
        t.direction[0] = at<float>(rdram, g_base + kDirection);
        t.direction[1] = at<float>(rdram, g_base + kDirection + 8);
        t.brake = at<float>(rdram, g_base + kBrake);
        t.skid = at<int32_t>(rdram, g_base + kSkid) != 0;
        t.contact = at<int32_t>(rdram, g_base + kContact);
        for (int i = 0; i < 5; ++i)
            t.suspension[i] = at<float>(rdram, g_base + kSuspension + 4 * i);
        return t;
    }
}
