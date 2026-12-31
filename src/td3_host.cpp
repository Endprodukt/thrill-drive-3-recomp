// Fenster, Renderer und Pause-Menü des Spiels nach den Einstellungen des Spielers.
#include "td3_menu.h"
#include "td3_console_ui.h"
#include "td3_io.h"
#include "td3_link.h"
#include "td3_telemetry.h"
#include "td3_outputs.h"
#include "td3_reach.h"
#include "td3_restart.h"
#include "td3_room.h"
#include "td3_achievements.h"
#include "td3_textures.h"
#include "td3_traffic.h"

#include "ps2_runtime.h"
#include "runtime/ps2_host_video.h"
#ifdef __ANDROID__
#include "touch.h"
#endif

#include "imgui.h"
#include "raylib.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <set>
#include <string>
#include <vector>

// (td3_controls: die Menütöne werden Klicks des Lenkrads; der Haken sitzt im SPU2 von PS2Recomp, iop_spu2.cpp)
extern "C" void (*ps2x_spu2_keyon_hook)(uint32_t core, uint32_t voice, uint32_t startAddress);

namespace
{
    // Feste Teile der Rennanzeige, die im Breitbild an den Rand rücken: Erkennungszeichen und Bereich. Alles andere
    // (Abbiegepfeile, Meldungen, Schilder über den Autos, Menüs) bleibt an seinem Platz.
    constexpr GSHdHudArea kHudAreas[] = {
        {{8, 20, 64, 48}, {4, 14, 174, 54}, false},            // TIME
        {{14, 404, 59, 469}, {8, 374, 66, 474}, false},        // Gang
        {{558, 8, 638, 32}, {520, 0, 640, 104}, true},         // RANK
        {{494, 123, 606, 243}, {468, 96, 640, 264}, true},     // Radar
        {{512, 312, 628, 408}, {456, 288, 640, 454}, true},    // Drehzahl, Tempo, Gurt
        {{538, 454, 598, 474}, {534, 452, 634, 478}, true},    // CREDIT(S)
        {{512, 312, 628, 408}, {80, 215, 250, 362}, false, true}, // Abbiegepfeil links, aus Flächen ohne Textur
        {{512, 312, 628, 408}, {380, 215, 640, 362}, true, true}, // Abbiegepfeil rechts
    };

    constexpr float kUnitsPerKmh = 2.8f / 60.0f; // was ein Auto je Bild und km/h zurücklegt (td3_ffb_telemetry.cpp)

    class HostUi final : public PS2HostUi
    {
    public:
        HostUi() { ps2HostUi() = this; }

        void Configure(PS2HostVideo &video) override
        {
            td3::restartWaitOld();
#ifdef __ANDROID__ // Vorgaben fürs Handy; eine vorhandene Datei (auch eine vom PC) geht vor, nur Vulkan gibt es hier nicht
            m_settings.applyPreset(td3::Settings::NativeHigh);
            m_settings.internalScale = 2, m_settings.anisotropy = 4;
#endif
            m_settings.load(m_menu.iniPath);
#ifdef __ANDROID__
            m_settings.vulkan = false;
            m_settings.roomsNotice = false; // den Launcher, in dem man beitritt, gibt es hier nicht
#endif
            m_settings.apply(video);
            td3::setSunGlare(m_settings.sunGlare);
            td3::trafficConfigure(m_settings.earlyTraffic);
            if (m_settings.highResolution)
            {
                td3::texturesInit();
                td3::texturesConfigure(m_settings.exportTextures, m_settings.texturePacks);
            }
            video.hudAreas = {std::begin(kHudAreas), std::end(kHudAreas)};
            m_menu.inGame = m_menu.controls.panel = true;
            ps2x_spu2_keyon_hook = [](uint32_t, uint32_t, uint32_t startAddress) { td3::Controls::ffb_sound(startAddress); };
            m_menu.configPath = td3::gameConfigPath();
            m_menu.page = td3::Menu::Video;
            m_menu.startedHighResolution = m_settings.highResolution;
            m_menu.startedVulkan = m_settings.vulkan;
            td3::startOutputs(m_settings.outputMode, m_settings.outputPort, m_settings.outputGame);
            m_menu.networkPath = std::filesystem::path(m_menu.configPath).replace_filename("network.xml").string();
            m_settings.networkId = td3::readNetworkId(m_menu.networkPath);
            startLink();
            td3::linkSetPhase(td3::LinkPhase::Starting);
            video.unthrottled = true;
            video.volume = 0.0f;
        }

        bool Draw(PS2Runtime &runtime, PS2HostVideo &video) override
        {
#ifdef __ANDROID__
            td3TouchFrame(runtime, m_open, m_loading);
#endif
            const bool open = drawFrame(runtime, video);
            if (!open) // im angehaltenen Bild bleibt das Tempo, wie es war
            {
                video.hd.speed = m_car.valid ? m_car.speed * kUnitsPerKmh : 0.0f;
                impacts(video.hd.impact);
            }
            measureDetail(video, open);
            saveShot();
            return open;
        }

        // Wo das eigene Auto anstößt oder entlangschleift, für Funken und Splitter (wie das Lenkrad in td3_ffb_telemetry.cpp:
        // das Spiel meldet die Berührung, die Seite kommt aus der Querbeschleunigung)
        void impacts(GSHdSettings::Impact &out)
        {
            const td3::Telemetry &t = m_car;
            out.scrape = 0.0f;
            const double now = GetTime();
            if (!t.valid || !m_settings.debris)
            {
                m_hitHave = false;
                if (m_hitLost < 0)
                    m_hitLost = now;
                m_scrape = 0.0f;
                return;
            }
            // (fehlt das Auto nur ein Bild lang, mitten im Unfall, gilt es nicht als neu gefunden)
            if (m_hitLost >= 0 && now - m_hitLost > 1.0)
                m_hitSince = 0.0f;
            m_hitLost = -1.0;
            if (m_hitHave && t.position[0] == m_hitPos[0] && t.position[2] == m_hitPos[2])
            {
                out.scrape = m_scrape; // (das Spiel hat in diesem Bild nicht gerechnet)
                return;
            }
            // Nach einer Unfallszene oder dem Zurücksetzen auf die Strecke ist der Unterschied zum letzten Schritt kein Stoß
            if (m_hitHave)
            {
                const float gap = static_cast<float>(now - m_hitTime);
                const float way = std::hypot(t.position[0] - m_hitPos[0], t.position[2] - m_hitPos[2]);
                if ((gap > 0.25f && std::fabs(m_hitSpeed - t.speed) > 3.0f) || way > std::max(t.speed, m_hitSpeed) * 2.8f * std::min(gap, 0.1f) * 2.5f + 30.0f)
                {
                    m_hitHave = false;
                    m_hitSince = std::min(m_hitSince, 2.0f);
                    m_scrape = 0.0f;
                }
            }
            const float dt = m_hitHave ? std::clamp(static_cast<float>(now - m_hitTime), 1.0f / 60, 0.1f) : 0.0f;
            const float vx = dt > 0 ? (t.position[0] - m_hitPos[0]) / dt : 0.0f, vz = dt > 0 ? (t.position[2] - m_hitPos[2]) / dt : 0.0f;
            if (m_hitHave && dt > 0)
            {
                // Querbeschleunigung in g, nach rechts positiv: wer nach rechts geworfen wird, ist links angestoßen
                const float across = ((vx - m_hitVel[0]) * t.direction[1] - (vz - m_hitVel[1]) * t.direction[0]) / dt / 10.0f / 9.81f;
                const float loss = std::max(0.0f, m_hitSpeed - t.speed);
                const bool sudden = loss > (t.brake > 0.5f ? 4.5f : 3.0f);
                m_hitSince += dt;
                // (die Wand meldet das Spiel mit ihrer Seite: 1 links, 2 rechts)
                if ((t.contact & 3) == 1 || (t.contact & 3) == 2)
                    m_hitSide = (t.contact & 3) == 1 ? -1.0f : 1.0f;
                else if (std::fabs(across) > 0.3f || !(m_hitContact & 7))
                    m_hitSide = across > 0 ? -1.0f : 1.0f;
                // (in den ersten Sekunden wird das Auto noch auf die Strecke gesetzt)
                if (m_hitSince > 3.0f && ((t.contact && ((t.contact & ~m_hitContact) || loss > 2.5f)) || sudden))
                {
                    const float least = ((t.contact & 8) || sudden) ? 0.85f : (t.contact & 4) ? 0.65f : 0.3f;
                    out.hit = std::clamp(0.3f + loss / 12.0f + std::min(std::fabs(across), 3.0f) * 0.08f, least, 1.0f); // (an der Wand springt die Position: zig g)
                    out.side = std::fabs(across) < 0.4f && loss > 3.0f ? 0.0f : m_hitSide;
                    out.car = (t.contact & 4) != 0;
                    ++out.hits;
                }
                m_scrape = m_hitSince > 3.0f && (t.contact & 7) && t.speed > 15.0f ? m_hitSide * std::clamp(t.speed / 120.0f, 0.2f, 1.0f) : 0.0f;
            }
            out.scrape = m_scrape;
            m_hitHave = true;
            m_hitTime = now;
            std::copy(t.position, t.position + 3, m_hitPos);
            m_hitVel[0] = vx;
            m_hitVel[1] = vz;
            m_hitSpeed = t.speed;
            m_hitContact = t.contact;
        }

        bool drawFrame(PS2Runtime &runtime, PS2HostVideo &video)
        {
            updateInput(runtime);
            if (m_loading)
            {
                m_loading = !gameShown(runtime);
                if (m_loading)
                    drawLoading();
                else
                {
                    m_shownAt = GetTime();
                    video.unthrottled = false;
                    m_settings.apply(video);
                }
                return false;
            }
            skipWait(runtime, video);
            const td3::LinkPhase phase = linkPhase(runtime);
            td3::linkSetPhase(phase);
            m_phase = phase;
            if (td3::g_gameConfigChanged.exchange(false))
                m_settings.readGameConfig(td3::gameConfigPath()); // im Testmenü gespeichert: das Pause-Menü zeigt dieselben Werte
            const bool quitKey = m_controls.action_active("quit"), quitPressed = quitKey && !m_quitHeld;
            m_quitHeld = quitKey;
            if (quitPressed && !m_open)
                runtime.requestStop(); // (im Menü führt die Taste zurück)
            const bool menuKey = m_controls.action_active("menu"), menuPressed = menuKey && !m_menuHeld;
            m_menuHeld = menuKey;
            const bool back = m_open && m_controls.menu_nav().back, backPressed = (back && !m_backHeld) || quitPressed;
            m_backHeld = back;
            if (m_open || menuPressed)
                td3::console::setSound(m_settings.sound && m_settings.menuSounds ? m_settings.volume : 0);
            if (!m_open && menuPressed)
            {
                m_open = true;
                m_menu.status.clear();
                m_menu.openPanel();
            }
            else if (m_open && !m_menu.busy && (menuPressed || (backPressed && !m_menu.panelBack())))
                closeMenu();
            if (!m_open)
            {
                video.hd.effects.wiperPreview = false; // nur zum Einrichten im Menü
                linkNotice(phase);
                return false;
            }

            const float width = static_cast<float>(GetRenderWidth()), height = static_cast<float>(GetRenderHeight());
            // nach der Höhe des Bilds, damit es auch vom Sofa aus zu lesen ist: 600 Zeilen im Maß des Menüs
            const float scale = std::max(0.5f, std::round(std::min(height / 600.0f, width / 960.0f) * 20.0f) / 20.0f);
            const ImGuiStyle previous = ImGui::GetStyle();
            td3::applyMenuStyle(scale);
            ImGuiIO &io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            loadFont();

            td3::feed_nav(m_menu.controls);
            ps2UiBegin();
            ImGui::PushFont(m_menuFont ? m_menuFont : m_font, kFontSize * scale);
            td3::console::headSize = 32.0f * scale;
            if (!m_logo)
                m_logo = loadPicture(L"LOGO", m_logoShape);
            if (m_menu.startedHighResolution)
            {
                const td3::TextureStats stats = td3::textureStats();
                m_menu.texturesInfo = std::to_string(stats.packPictures) + " pictures in textures\\replace, " + std::to_string(stats.replaced) +
                                      " of them drawn so far. Exported: " + std::to_string(stats.exported) + " now, " + std::to_string(stats.known) + " in textures\\dump.";
            }
            m_menu.drawPanel(scale, m_logo, m_logoShape);
            ImGui::PopFont();
            ps2UiEnd();
            ImGui::GetStyle() = previous;

            m_settings.apply(video);
            td3::setSunGlare(m_settings.sunGlare);
            td3::trafficConfigure(m_settings.earlyTraffic);
            td3::texturesConfigure(m_settings.exportTextures, m_settings.texturePacks);
            if (m_menu.rescanTextures)
            {
                m_menu.rescanTextures = false;
                td3::texturesRescan();
            }
            if (m_menu.resume || m_menu.quit || m_menu.restart)
            {
                if (m_menu.restart)
                    td3::restartAsk();
                if (m_menu.quit || m_menu.restart)
                    runtime.requestStop();
                m_menu.resume = m_menu.quit = m_menu.restart = false;
                closeMenu();
            }
            return m_open;
        }

        void Shutdown() override
        {
            if (m_hub.ffb_active())
                TraceLog(LOG_INFO, "FFB: %s", m_hub.ffb_report().c_str());
            m_controls.ffb_stop();
            m_hub.shutdown();
        }

        void Ended() override { td3::restartNow(); }

    private:
        void closeMenu()
        {
            if (m_menu.dirty)
                m_menu.save();
            m_settings.wiperPreview = false;
            m_open = false;
            m_startHeld = true;
        }

        // Das Spiel ist da, sobald sein Vorspann das Konami-Logo zeigt (openProcTitle_ProgLogo). Meldet der Systemtest einen
        // Fehler oder ruft jemand das Testmenü auf, kommt er nie dorthin; dann gibt die Zeit oder die Taste das Bild frei.
        bool gameShown(PS2Runtime &runtime)
        {
            uint32_t state[2]; // Abschnitt des Vorspanns und Schritt darin
            std::memcpy(state, runtime.memory().getRDRAM() + kOpeningState, sizeof(state));
            return (state[0] == kOpeningLogo && state[1] >= kLogoStep) || m_controls.action_active("test") || GetTime() > kLoadingLimit;
        }

        // Zwischen der Autowahl und dem Rennen lädt das Spiel und zeigt dazu gut 20 s lang zwei Hinweise; nach dem Ergebnis
        // lädt es den Vorspann neu, bei schwarzem Bild. So lange läuft es ungebremst und stumm; im Verbund nicht, dort
        // warten die Geräte aufeinander.
        void skipWait(PS2Runtime &runtime, PS2HostVideo &video)
        {
            uint32_t section, ready;
            std::memcpy(&section, runtime.memory().getRDRAM() + kOpeningState, sizeof(section));
            std::memcpy(&ready, runtime.memory().getRDRAM() + kRaceReady, sizeof(ready));
            if (section == kOpeningDecision)
                m_wait = Wait::Race;
            else if (section < kOpeningLogo && m_section > kOpeningDecision)
                m_wait = Wait::Opening;
            else if (m_wait == Wait::Race && section < kOpeningDecision)
                m_wait = Wait::None;
            m_section = section;
            if (td3::linkActive() || m_controls.action_active("test"))
                m_wait = Wait::None;
            const bool waiting = (m_wait == Wait::Race && section > kOpeningDecision && ready == 0) ||
                                 (m_wait == Wait::Opening && section < kOpeningLogo);
            if (waiting && !video.unthrottled)
            {
                m_waitEnds = GetTime() + kWaitLimit;
                video.unthrottled = true;
                video.volume = 0.0f;
            }
            else if (video.unthrottled && (!waiting || GetTime() > m_waitEnds))
            {
                m_wait = Wait::None;
                video.unthrottled = false;
                m_settings.apply(video);
            }
        }

        // Was dieses Spiel gerade tut, für die anderen im Verbund: aus dem Abschnitt des Vorspanns (6 Logo, 7 Film, 8 Titel,
        // 12 Strecke und Lage, 13 Auto, 14 "Your selection", 15/16 Hinweise, dann bleibt 16 bis nach dem Ergebnis)
        td3::LinkPhase linkPhase(PS2Runtime &runtime)
        {
            uint32_t section, ready;
            std::memcpy(&section, runtime.memory().getRDRAM() + kOpeningState, sizeof(section));
            std::memcpy(&ready, runtime.memory().getRDRAM() + kRaceReady, sizeof(ready));
            m_raceShown = section > kOpeningDecision && (m_raceShown || ready);
            if (section < kOpeningLogo)
                return td3::LinkPhase::Starting;
            if (section < kOpeningCourse)
                return td3::LinkPhase::Attract;
            if (section <= kOpeningDecision)
                return td3::LinkPhase::Selecting;
            return m_raceShown ? td3::LinkPhase::Racing : td3::LinkPhase::Loading;
        }

        // Der Verbund sagt im Bild, was die Verbindung tut, und in network.log (wie im MidV Recomp, link_notice_tick): ein
        // Gast, der den Gastgeber noch nicht erreicht hat, ein Gastgeber, bei dem noch niemand ist, wer dazukam oder ging,
        // was die anderen tun, während man wählt oder lädt, eine schwache Leitung (Ping über 200 ms oder ein Zehntel der
        // Pakete verloren) und eine, die nichts mehr bringt. [link] notices schaltet es für das Internet, notices_lan für
        // das lokale Netz, show_ping zeigt dauernd den Ping. Jedes Bild, solange das Menü zu ist.
        // Sucht einmal je Grafikkarte den höchsten Detailgrad, der mit Reserve 60 Bilder je Sekunde schafft: im ersten Rennen,
        // während die Uhr des Spiels steht. Regen und volle Straßen kosten mehr als das gemessene Bild, daher die Reserve.
        void measureDetail(PS2HostVideo &video, bool open)
        {
            constexpr float kEnough = 8.5f; // ms je Bild
            if (!video.measured.empty())
            {
                const std::vector<float> measured = std::move(video.measured);
                video.measured.clear();
                if (measured.front() <= 0.0f) // noch keine Szene zu sehen
                    return;
                int best = td3::Settings::Low;
                // (wird eine Stufe zu langsam, misst der Runner die höheren nicht mehr)
                std::string times;
                for (size_t i = 0; i < measured.size(); ++i)
                {
                    times += TextFormat(" %.1f", measured[i]);
                    if (measured[i] <= kEnough)
                        best = static_cast<int>(i);
                }
                static const char *const names[] = {"Low", "Medium", "High", "Ultra"};
                std::cout << "[td3] detail:" << times << " ms on " << video.graphicsCard << ", " << names[best] << std::endl;
                m_settings.applyDetail(static_cast<td3::Settings::Detail>(best));
                m_settings.measuredCard = video.graphicsCard;
                m_settings.apply(video);
                m_menu.save();
                m_note = std::string("Graphics detail for this computer: ") + names[best];
                m_noteUntil = GetTime() + 5.0;
                return;
            }
            if (open || !m_settings.autoDetail || video.graphicsCard.empty() || m_settings.measuredCard == video.graphicsCard || !m_car.valid || video.unthrottled)
                return;
            for (int i = 0; i < td3::Settings::DetailCount; ++i)
            {
                td3::Settings settings = m_settings;
                settings.applyDetail(static_cast<td3::Settings::Detail>(i));
                PS2HostVideo as = video;
                settings.apply(as);
                video.measure.push_back(as.hd);
            }
        }

        // Allein gespielt: die Liste der öffentlichen Räume wird mitgehört (td3_reach.h), und ein Raum, der öffnet, steht
        // einige Sekunden als Zeile über dem Bild; kurz nach dem Start die, die schon offen sind. [link] rooms_show, rooms_notice.
        void roomsNotice(bool alone, double t, double running)
        {
            reach::listen(alone && m_settings.roomsShow && m_settings.roomsNotice, m_settings.roomsServer);
            if (!alone || t < m_roomsNext || running < 8.0)
                return;
            m_roomsNext = t + 0.5;
            std::vector<reach::Room> fresh;
            for (const reach::Room &r : reach::rooms())
                if (!r.playing && !r.full() && m_roomsKnown.insert(r.id).second)
                    fresh.push_back(r);
            if (fresh.empty())
                return;
            if (fresh.size() == 1)
                m_note = (fresh[0].name.empty() || fresh[0].name == "Player" ? std::string("Somebody") : fresh[0].name) + " has a room open (" + std::to_string(fresh[0].players) +
                         " of " + std::to_string(fresh[0].cabinets) + ") - launcher, Network / Link: join";
            else
                m_note = std::to_string(fresh.size()) + " public rooms are open - launcher, Network / Link: join";
            m_noteUntil = t + 8.0;
            room::log("public rooms: notice over the game - %s", m_note.c_str());
        }

        void linkNotice(td3::LinkPhase own)
        {
            const td3::LinkStatus st = td3::linkStatus();
            std::vector<std::string> lines;
            bool warning = false;
            int kind = 0; // was gesagt wird, fürs Log: 1 nicht erreicht, 2 unterbrochen, 3 schwach, 4 kein Verbund, 5 abgewiesen
            const double t = GetTime(), running = t - m_shownAt;
            const bool host = st.mode == 1, connected = host || st.hostReached;
            int count = 0;
            for (int id = 1; id <= 8; ++id)
                count += st.cabinet[id].here;
            const auto label = [&](int id) { return st.cabinet[id].name.empty() ? "Cabinet " + std::to_string(id) : st.cabinet[id].name; };
            const auto linked = [&](const std::string &what) { return what + " - " + std::to_string(count + 1) + " players are linked"; };
            roomsNotice(st.mode == 0, t, running);
            if (!st.mode)
            {
                if (!st.problem.empty() && running < 20.0)
                {
                    lines = {st.problem, "This game runs alone."};
                    warning = true;
                    kind = 4;
                }
            }
            else if (connected)
            {
                for (int id = 1; id <= 8; ++id)
                {
                    const td3::LinkCabinet &c = st.cabinet[id];
                    const bool was = m_peers & (1u << id);
                    if (c.here && !was && (host || m_linked))
                        event(linked(label(id) + " has joined"), 5.0);
                    else if (!c.here && was)
                        event(count ? linked(m_names[id] + " has left") : "The other players have left - you play alone", 5.0);
                    else if (c.here && own == td3::LinkPhase::Attract && c.phase == td3::LinkPhase::Selecting && m_phases[id] == td3::LinkPhase::Attract)
                        event(label(id) + " starts a race - press START to join in", 6.0);
                    if (c.here)
                        m_names[id] = label(id);
                    m_phases[id] = c.here ? c.phase : td3::LinkPhase::Unknown;
                    m_peers = (m_peers & ~(1u << id)) | (c.here ? 1u << id : 0u);
                }
                if (!host && !m_linked && count)
                    event(linked("Connected to the host"), 4.0);
                m_linked = m_linked || count;
            }
            if (st.mode && !connected)
            {
                if (!st.problem.empty())
                {
                    lines.push_back(st.problem);
                    if (st.searching && running >= 10.0)
                        lines.push_back("None found yet. Is the host's game running in this network?");
                    warning = !st.searching;
                    kind = warning ? 5 : 0;
                }
                else if (m_linked)
                {
                    lines.push_back(TextFormat("The connection to the host is interrupted (%d s). This game keeps trying.", st.silentMs / 1000));
                    warning = true;
                    kind = 2;
                }
                else if (running >= 10.0)
                {
                    lines.push_back(TextFormat("The host is not reached (%d s). Is the host's game running?", static_cast<int>(running)));
                    lines.push_back("This game keeps trying; network.log beside the programs says why.");
                    warning = true;
                    kind = 1;
                }
                else if (running >= 2.0)
                    lines.push_back("Connecting to the host ...");
            }
            else if (st.mode && !count)
            {
                if (t < m_eventUntil)
                    lines.push_back(m_event);
                else if (host && !m_linked && running < 12.0)
                    lines.push_back("Linked play: waiting for the other players to join");
            }
            else if (st.mode)
            {
                if (st.silentMs > 2500)
                {
                    lines.push_back(TextFormat("Connection interrupted: nothing from the other players for %d s", st.silentMs / 1000));
                    warning = true;
                    kind = 2;
                }
                else
                {
                    // (sechs Sekunden lang, dann eine Minute Ruhe: auf einer schwachen Leitung stünde es sonst dauernd da)
                    if ((st.worstPingMs > 200 || st.lossPercent >= 10) && t > m_weakUntil + 60.0)
                        m_weakUntil = t + 6.0;
                    if (t < m_weakUntil)
                    {
                        lines.push_back(st.worstPingMs >= 0 ? TextFormat("Weak connection: ping %d ms, %d %% lost - the other cars may jump", st.worstPingMs, st.lossPercent)
                                                            : "Weak connection - the other cars may jump");
                        warning = true;
                        kind = 3;
                    }
                    else if (t < m_eventUntil)
                        lines.push_back(m_event);
                    else if (own == td3::LinkPhase::Selecting || own == td3::LinkPhase::Loading)
                    {
                        // während man wählt oder wartet: was die anderen tun
                        static const char *const doing[] = {"", "'s game is starting", "", " is choosing course and car", " is loading the race", " is in a race"};
                        for (int id = 1; id <= 8; ++id)
                            if (st.cabinet[id].here && *doing[static_cast<int>(st.cabinet[id].phase)])
                                lines.push_back(label(id) + doing[static_cast<int>(st.cabinet[id].phase)]);
                    }
                }
            }
            if (kind != m_said)
            {
                if (kind)
                    room::log("link: notice over the game - %s (ping %d ms, %d %% lost, %d ms since anything arrived)", lines[0].c_str(), st.worstPingMs, st.lossPercent, st.silentMs);
                else
                    room::log("link: the notice over the game is gone (ping %d ms, %d %% lost)", st.worstPingMs, st.lossPercent);
                m_said = kind;
            }
            // (ein Verbund, der gar nicht zustande kam, hat keine Adressen: dann gilt, was für eines von beiden an ist)
            if (!(st.mode ? (st.local ? m_settings.linkNoticesLan : m_settings.linkNotices) : m_settings.linkNotices || m_settings.linkNoticesLan))
                lines.clear();
            if (lines.empty() && t < m_noteUntil)
                lines = {m_note};
            std::string ping;
            if (m_settings.linkShowPing && connected && count)
                ping = st.worstPingMs < 0 ? "Ping not measured" : st.lossPercent ? TextFormat("Ping %d ms, %d %% lost", st.worstPingMs, st.lossPercent) : TextFormat("Ping %d ms", st.worstPingMs);
            if (lines.empty() && ping.empty())
                return;

            const float width = static_cast<float>(GetRenderWidth()), height = static_cast<float>(GetRenderHeight());
            loadFont();
            ps2UiBegin();
            ImGui::PushFont(m_font, kFontSize);
            ImDrawList &list = *ImGui::GetForegroundDrawList();
            ImFont *font = ImGui::GetFont();
            const float size = std::max(16.0f, height / 26.0f), pad = size * 0.45f, round = size * 0.35f;
            if (!lines.empty())
            {
                // ein Kasten über dem unteren Bildrand, mittig
                float widest = 0.0f;
                for (const std::string &line : lines)
                    widest = std::max(widest, font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.c_str()).x);
                const float tall = static_cast<float>(lines.size()) * size * 1.3f, left = (width - widest) * 0.5f - 2.0f * pad;
                float y = height * 0.76f - tall;
                const ImVec2 from(left, y - pad), to(left + widest + 4.0f * pad, y + tall + pad * 0.6f);
                list.AddRectFilled(from, to, IM_COL32(8, 10, 14, 205), round);
                if (warning)
                    list.AddRect(from, to, IM_COL32(255, 180, 50, 230), round, 0, std::max(1.0f, size / 12.0f));
                for (const std::string &line : lines)
                {
                    list.AddText(font, size, ImVec2((width - font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.c_str()).x) * 0.5f, y), warning ? IM_COL32(255, 205, 110, 255) : IM_COL32_WHITE, line.c_str());
                    y += size * 1.3f;
                }
            }
            if (!ping.empty())
            {
                // klein am linken Rand unter der Zeitanzeige (die im Breitbild dort steht)
                const float small = size * 0.7f;
                const ImVec2 at(small * 0.8f, height * 0.12f), text = font->CalcTextSizeA(small, FLT_MAX, 0.0f, ping.c_str());
                list.AddRectFilled(ImVec2(at.x - small * 0.4f, at.y - small * 0.2f), ImVec2(at.x + text.x + small * 0.4f, at.y + text.y + small * 0.2f), IM_COL32(8, 10, 14, 150), small * 0.3f);
                list.AddText(font, small, at, st.worstPingMs > 200 || st.lossPercent >= 10 ? IM_COL32(255, 205, 110, 255) : IM_COL32(220, 225, 235, 255), ping.c_str());
            }
            ImGui::PopFont();
            ps2UiEnd();
        }

        void event(const std::string &what, double seconds)
        {
            m_event = what;
            m_eventUntil = GetTime() + seconds;
            room::log("link: %s", what.c_str());
        }

        // Für Tests: TD3_SHOTS=<Ordner> legt jede Sekunde ein Bild des fertigen Fensterinhalts ab (shot_<Sekunde>.png).
        // Bilder von außen (PrintWindow, Bildschirmfoto) bleiben stehen, wenn der Bildschirm aus ist.
        void saveShot()
        {
            static const char *folder = std::getenv("TD3_SHOTS");
            if (!folder || GetTime() < m_nextShot)
                return;
            m_nextShot = std::floor(GetTime()) + 1.0;
            ps2UiCapture([file = std::string(TextFormat("%s/shot_%03d.png", folder, static_cast<int>(m_nextShot) - 1))](std::vector<uint8_t> &pixels, uint32_t width, uint32_t height) {
                ExportImage(Image{pixels.data(), static_cast<int>(width), static_cast<int>(height), 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8}, file.c_str());
            });
        }

        static uint64_t loadPicture(const wchar_t *resource, float &shape)
        {
            const auto data = td3::exeResource(resource);
            if (data.empty())
                return 0;
            Image image = LoadImageFromMemory(".png", data.data(), static_cast<int>(data.size()));
            ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            const uint64_t picture = ps2UiPicture(static_cast<const uint8_t *>(image.data), image.width, image.height);
            shape = static_cast<float>(image.width) / static_cast<float>(image.height);
            UnloadImage(image);
            return picture;
        }

        void drawLoading()
        {
            if (!m_picture)
                m_picture = loadPicture(L"LOADING", m_pictureShape);
            const float width = static_cast<float>(GetRenderWidth()), height = static_cast<float>(GetRenderHeight());
            loadFont();
            ps2UiBegin();
            ImGui::PushFont(m_font, kFontSize);
            td3::drawLoading(m_picture, m_pictureShape, width, height,
                             "Loading, please wait ...", "Thrill Drive 3 is starting", -1.0f);
            ImGui::PopFont();
            ps2UiEnd();
        }

        void loadFont()
        {
#ifdef _WIN32
            const auto font = [](const char *name) { return std::string("C:/Windows/Fonts/") + name; };
#elif defined(__ANDROID__) // (android/native/start.cpp)
            const auto font = [](const char *name) { return std::string(std::getenv("TD3_HOME")) + "/fonts/" + name; };
#else // eigene Schriften neben dem Programm (third_party/fonts)
            const auto font = [](const char *name) { return std::string(GetApplicationDirectory()) + "fonts/" + name; };
#endif
            if (!m_font && FileExists(font(kFont).c_str()))
                m_font = ImGui::GetIO().Fonts->AddFontFromFileTTF(font(kFont).c_str(), kFontSize);
            // Das Menü: kräftigere Buchstaben, die Titel fett und schräg
            if (!m_menuFont && FileExists(font(kMenuFont).c_str()))
                m_menuFont = ImGui::GetIO().Fonts->AddFontFromFileTTF(font(kMenuFont).c_str(), kFontSize);
            if (!td3::console::head && FileExists(font(kHeadFont).c_str()))
                td3::console::head = ImGui::GetIO().Fonts->AddFontFromFileTTF(font(kHeadFont).c_str(), 32.0f);
        }

        // Geräte lesen, dem Spiel melden, was gedrückt ist, und seine Kraft ans Lenkrad geben
        void updateInput(PS2Runtime &runtime)
        {
            if (!m_inputStarted)
            {
                m_inputStarted = true;
                const HWND window = static_cast<HWND>(GetWindowHandle());
                m_menu.controls.window = window;
                m_hub.init(window, m_settings.controls.ignore_devices, false, m_settings.controls.sdl_gamepads, m_settings.controls.known_pads);
                m_ffbEnabled = m_settings.ffb.enabled, m_ffbDevice = m_settings.ffb.device, m_steer = m_settings.controls.steer.device;
                startForce();
                // Testläufe schicken Tasten als Fensternachrichten, die nur raylib sieht (tools/drive.py)
                if (std::getenv("TD3_TEST_KEYS"))
                    m_controls.key_source = [](int vk) { return testKeyDown(vk); };
            }
            if (m_ffbEnabled != m_settings.ffb.enabled || m_ffbDevice != m_settings.ffb.device || m_steer != m_settings.controls.steer.device)
            {
                m_ffbEnabled = m_settings.ffb.enabled, m_ffbDevice = m_settings.ffb.device, m_steer = m_settings.controls.steer.device;
                startForce();
            }
            m_hub.watch();
            td3::CabinetInputs in;
            m_controls.update(in, IsWindowFocused() || m_controls.key_source, ps2UiFrameTime(), m_open);
            const bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT); // Alt+Enter wechselt ins Vollbild
            m_startHeld = m_startHeld && in.start; // (was das Menü schloss, startet nicht auch noch das Spiel)
            td3::CabinetState state{in.coin, in.start && !alt && !m_startHeld, in.service, in.test, in.belt, in.gearUp, in.gearDown, in.steer, in.accel, in.brake, m_settings.beltAlways};
            if (m_open)
                state = {};
            td3::setCabinetState(state);

            const td3::WheelForce force = td3::wheelForce();
            td3::CabinetForce wheel;
            if (!m_open && force.ageMs < kForceTimeout)
                wheel = {force.torque, force.shake, force.period, force.damping, true};
            // die Fahrdaten: für das Telemetrie-Force-Feedback und für Recomp Achievements
            if (!m_achievements)
                td3::achievementsInit(runtime.memory().getRDRAM());
            m_achievements = true;
            td3::Telemetry &car = m_car = {};
            if (m_settings.ffb.model == 1 || td3::achievementsActive() || (m_menu.startedVulkan && (m_settings.speedBlur || m_settings.autoDetail || m_settings.debris)))
                car = td3::readTelemetry(runtime.memory().getRDRAM(), GetTime());
            if (m_settings.ffb.model == 1)
                m_controls.ffb_telemetry(wheel.live ? car : td3::Telemetry{}, GetTime());
            {
                int players = 1;
                for (uint32_t bits = m_peers; bits; bits &= bits - 1) // die anderen im Verbund
                    players++;
                td3::achievementsFrame(m_phase, players, car);
            }
            td3::texturesFrame(m_phase == td3::LinkPhase::Racing);
            if (!m_open)
                m_controls.ffb_update(wheel);
            else if (m_hub.ffb_active())
                m_controls.ffb_update({});
        }

        // Der Verbund nach thrilldrive3.ini (lokales Netz) oder, aus einem Raum des Launchers, nach TD3_LINK (host|join),
        // TD3_LINK_ADDRESS, TD3_LINK_PORT und TD3_LINK_ID für diesen Start
        void startLink()
        {
            int mode = m_settings.linkMode, port = m_settings.linkPort, id = m_settings.networkId;
            std::string address = m_settings.linkAddress;
            if (const char *room = std::getenv("TD3_LINK"); room && *room)
            {
                mode = std::string(room) == "host" ? 1 : 2;
                const char *a = std::getenv("TD3_LINK_ADDRESS"), *p = std::getenv("TD3_LINK_PORT"), *i = std::getenv("TD3_LINK_ID");
                address = a ? a : "";
                port = p ? std::clamp(std::atoi(p), 1, 65535) : port;
                id = i ? std::clamp(std::atoi(i), 1, 4) : id;
            }
            // (der Name, den der Launcher vorgibt, sagt den anderen nichts: dann heißt dieser Automat nach seiner Nummer)
            td3::startLink(mode, address, port, static_cast<uint8_t>(id), m_settings.playerName == "Player" ? "" : m_settings.playerName, m_settings.linkSmooth);
        }

        void startForce()
        {
            TraceLog(LOG_INFO, "FFB: %s", m_controls.ffb_start(static_cast<HWND>(GetWindowHandle())).c_str());
        }

        static bool testKeyDown(int vk)
        {
            if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
                return IsKeyDown(vk);
            switch (vk)
            {
            case 0x0D: return IsKeyDown(KEY_ENTER);
            case 0x1B: return IsKeyDown(KEY_ESCAPE);
            case 0x25: return IsKeyDown(KEY_LEFT);
            case 0x26: return IsKeyDown(KEY_UP);
            case 0x27: return IsKeyDown(KEY_RIGHT);
            case 0x28: return IsKeyDown(KEY_DOWN);
            case 0x71: return IsKeyDown(KEY_F2);
            case 0x72: return IsKeyDown(KEY_F3);
            default: return false;
            }
        }

        static constexpr int64_t kForceTimeout = 1500; // ms, das Testmenü schickt nur einen Befehl je Sekunde; danach steht das Spiel, und das Lenkrad wird losgelassen
#ifdef _WIN32
        static constexpr const char *kFont = "segoeui.ttf", *kMenuFont = "seguisb.ttf", *kHeadFont = "seguibli.ttf";
#else
        static constexpr const char *kFont = "Roboto-Medium.ttf", *kMenuFont = "Roboto-Medium.ttf", *kHeadFont = "BarlowCondensed-BoldItalic.ttf";
#endif
        static constexpr float kFontSize = 16.0f;
        td3::Settings m_settings;
        td3::InputHub m_hub;
        td3::Controls m_controls{m_settings, m_hub};
        td3::Menu m_menu{m_settings, td3::settingsPath(), m_hub, m_controls};
        bool m_inputStarted = false, m_menuHeld = false, m_backHeld = false, m_quitHeld = false, m_startHeld = false;
        bool m_ffbEnabled = true;
        std::string m_ffbDevice, m_steer; // womit die Kraftausgabe zuletzt gestartet wurde
        ImFont *m_font = nullptr, *m_menuFont = nullptr;
        bool m_open = false;

        static constexpr uint32_t kOpeningState = 0x1ee9538, kOpeningLogo = 6, kLogoStep = 20;
        static constexpr uint32_t kOpeningCourse = 12;   // die Wahl der Strecke; davor Logo, Film und Titel
        static constexpr uint32_t kOpeningDecision = 14; // openProcTitle_ProgDecision ("Your selection")
        static constexpr uint32_t kRaceReady = 0x4a06d8; // 0, bis das Rennen geladen ist und die Kamerafahrt beginnt
        static constexpr double kWaitLimit = 30.0;       // Sekunden
        static constexpr double kLoadingLimit = 60.0; // s
        bool m_loading = true;
        enum class Wait
        {
            None,
            Race,    // das Auto ist gewählt, das Rennen noch nicht da
            Opening, // das Rennen ist vorbei, der Vorspann noch nicht da
        };
        Wait m_wait = Wait::None;
        uint32_t m_section = 0; // Abschnitt des Vorspanns im letzten Bild
        double m_waitEnds = 0.0;
        // Hinweise des Verbunds (linkNotice)
        td3::Telemetry m_car;     // das eigene Auto in diesem Bild
        // impacts(): der Stand des letzten Bilds
        bool m_hitHave = false;
        double m_hitTime = 0.0;
        float m_hitPos[3]{}, m_hitVel[2]{}, m_hitSpeed = 0.0f, m_hitSince = 0.0f, m_hitSide = 1.0f, m_scrape = 0.0f;
        int m_hitContact = 0;
        double m_hitLost = -1.0; // seit wann das Auto fehlt (-1: es ist da)
        std::string m_note;       // ein Hinweis im Bild
        double m_noteUntil = 0.0;
        double m_roomsNext = 0.0;              // roomsNotice: nächster Blick auf die Liste
        std::set<std::string> m_roomsKnown;    // ... und die Räume, die schon gesagt sind
        double m_shownAt = 0.0;   // seit wann das Spiel zu sehen ist
        bool m_raceShown = false; // das Rennen ist geladen
        bool m_linked = false;    // es war schon jemand verbunden
        td3::LinkPhase m_phase = td3::LinkPhase::Unknown; // was dieses Spiel gerade tut
        bool m_achievements = false;                      // Recomp Achievements ist angemeldet
        uint32_t m_peers = 0;     // wer im letzten Bild da war, Bit n = ID n
        std::string m_names[9];
        td3::LinkPhase m_phases[9]{};
        std::string m_event;      // was zuletzt geschah, bis m_eventUntil
        double m_eventUntil = 0.0, m_weakUntil = -100.0;
        int m_said = 0;
        double m_nextShot = 0.0;
        uint64_t m_picture = 0; // das Ladebild
        float m_pictureShape = 1.0f;
        uint64_t m_logo = 0; // im Menü
        float m_logoShape = 1.0f;
    };

    HostUi g_hostUi;
}
