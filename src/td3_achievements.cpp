#include "td3_achievements.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef TD3_ACHIEVEMENTS
#include "rl_achievements.h"
#endif

namespace td3
{
#ifdef TD3_ACHIEVEMENTS
    namespace
    {
        constexpr uint32_t kRamSize = 0x02000000; // der Hauptspeicher des Automaten, Adressen wie im Spiel (0 .. 32 MB)
        constexpr const char *kGameId = "thrill-drive-3-recomp";
        constexpr const char *kVersion = "0.1.0";
        // Bestenlisten der Liste bei RecompLauncher (Nummern bleiben, wie sie sind)
        constexpr uint32_t kBoardTopSpeed = 1; // km/h, die höchste eines Rennens

        bool g_active = false;
        LinkPhase g_phase = LinkPhase::Unknown;
        int g_players = 1, g_top = 0, g_races = 0;
        double g_raceFrames = 0;
        bool g_hit = false;

        uint32_t readRam(uint32_t address, uint8_t *buffer, uint32_t bytes, void *ram)
        {
            if (address >= kRamSize || bytes > kRamSize - address)
                return 0;
            std::memcpy(buffer, static_cast<const uint8_t *>(ram) + address, bytes);
            return bytes;
        }

        void presence(LinkPhase phase, int players)
        {
            char text[96];
            const char *linked = players > 1 ? "linked play, " : "";
            switch (phase)
            {
            case LinkPhase::Selecting: std::snprintf(text, sizeof(text), "Choosing course and car%s", players > 1 ? " (linked play)" : ""); break;
            case LinkPhase::Loading: std::snprintf(text, sizeof(text), "Loading a race%s", players > 1 ? " (linked play)" : ""); break;
            case LinkPhase::Racing:
                if (players > 1)
                    std::snprintf(text, sizeof(text), "Racing, %s%d players", linked, players);
                else
                    std::snprintf(text, sizeof(text), "Racing");
                break;
            default: std::snprintf(text, sizeof(text), "Attract mode"); break;
            }
            rl_ach_presence(text);
        }
    }

    void achievementsInit(uint8_t *rdram)
    {
        // RL_SESSION: von RecompLauncher gestartet; RL_ACH_TEST: der Prüfmodus der Bibliothek (schreibt jede Meldung mit)
        const char *session = std::getenv("RL_SESSION"), *test = std::getenv("RL_ACH_TEST");
        g_active = (session && *session) || (test && *test);
        if (!g_active)
            return;
        rl_ach_set_info(kGameId, kVersion);
        rl_ach_init("ps2", readRam, rdram);
    }

    bool achievementsActive() { return g_active; }

    void achievementsFrame(LinkPhase phase, int players, const Telemetry &car)
    {
        if (!g_active)
            return;
        rl_ach_frame();
        if (phase != g_phase || players != g_players)
            presence(phase, players);
        if (phase == LinkPhase::Racing && g_phase != LinkPhase::Racing)
        {
            g_top = 0;
            g_raceFrames = 0;
            g_hit = false;
            rl_ach_event("race_started");
            if (players >= 2)
                rl_ach_event("linked_race");
            if (players >= 4)
                rl_ach_event("linked_race_4");
        }
        if (phase == LinkPhase::Racing && car.valid)
        {
            g_raceFrames++;
            const int speed = static_cast<int>(car.speed);
            if (speed > g_top)
            {
                // die Schwellen einmal je Rennen, beim Überschreiten
                for (const int mark : {100, 150, 200, 250})
                    if (g_top < mark && speed >= mark)
                    {
                        char name[24];
                        std::snprintf(name, sizeof(name), "speed_%d", mark);
                        rl_ach_event(name);
                    }
                g_top = speed;
            }
            if (car.contact & 8)
            {
                if (!g_hit)
                    rl_ach_event("hard_crash");
                g_hit = true;
            }
        }
        // das Rennen samt Ergebnis ist vorbei (die Phase bleibt bis nach dem Ergebnis "Racing")
        // (gezählt wird nur ein gefahrenes Rennen: wer stehen bleibt, bis die Zeit abläuft, hat keines gespielt)
        if (g_phase == LinkPhase::Racing && phase != LinkPhase::Racing && g_raceFrames > 20 * 60 && g_top >= 60)
        {
            g_races++;
            rl_ach_event("race_played");
            if (!g_hit && g_top >= 150)
                rl_ach_event("race_without_hard_crash");
            if (g_races == 3)
                rl_ach_event("three_races_in_a_row");
            if (g_top > 0)
                rl_ach_lboard(kBoardTopSpeed, g_top);
        }
        g_phase = phase;
        g_players = players;
    }

    void achievementsShutdown()
    {
        if (g_active)
            rl_ach_shutdown();
        g_active = false;
    }
#else
    void achievementsInit(uint8_t *) {}
    bool achievementsActive() { return false; }
    void achievementsFrame(LinkPhase, int, const Telemetry &) {}
    void achievementsShutdown() {}
#endif
}
