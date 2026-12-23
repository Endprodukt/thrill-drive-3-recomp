// Aufbau, Farben und Bedienelemente wie im MidV Recomp Launcher.
#include "td3_menu.h"
#include "td3_link.h"
#include "td3_outputs.h"
#include "td3_room.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace td3
{
    namespace
    {
        const ImVec4 kWarning(1.0f, 0.8f, 0.3f, 1.0f), kGood(0.55f, 0.9f, 0.55f, 1.0f);

        bool edited(Menu &m, bool changed)
        {
            if (changed)
                m.dirty = true;
            return changed;
        }

        template <size_t N>
        bool combo(Menu &m, const char *label, int &value, const char *const (&items)[N])
        {
            bool changed = false;
            if (ImGui::BeginCombo(label, items[static_cast<size_t>(value)]))
            {
                for (size_t i = 0; i < N; ++i)
                    if (ImGui::Selectable(items[i], static_cast<int>(i) == value))
                        value = static_cast<int>(i), changed = true;
                ImGui::EndCombo();
            }
            return edited(m, changed);
        }

        void help(const char *text)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered() && ImGui::BeginTooltip())
            {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
                ImGui::TextUnformatted(text);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }

        void pageHome(Menu &m)
        {
            ImGui::TextWrapped("Thrill Drive 3 Recomp - the original program of Konami's arcade game, recompiled from the disk image. "
                               "Everything configured here is written to thrilldrive3.ini beside this launcher.");
            ImGui::Spacing();
            ImGui::SeparatorText("Game");
            for (const Menu::Check &check : m.checks)
                ImGui::TextColored(check.ok ? kGood : kWarning, "%s", check.text.c_str());
            if (m.setup)
                m.setup();
            static const char *const languages[] = {"Japanese", "English"};
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            combo(m, "Language", m.settings.language, languages);
            help("The texts, pictures and voices in the game. Both versions are Konami's own and part of the original disk image.");
            ImGui::SeparatorText("Game options (the test menu's)");
            static const char *const difficulties[] = {"1: Easiest", "2: Very easy", "3: Easy", "4: Medium", "5: Medium hard", "6: Hard", "7: Very hard", "8: Hardest"};
            static const char *const belts[] = {"Off", "Weak", "Hard"};
            static const char *const units[] = {"km/h", "mph"};
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            combo(m, "Difficulty", m.settings.difficulty, difficulties);
            edited(m, ImGui::Checkbox("Free play", &m.settings.freePlay));
            help("No coins: Start begins a game.");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            combo(m, "Seat belt power", m.settings.beltPower, belts);
            help("How hard the cabinet's belt tightens. Off: the game does not ask to fasten it.");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            combo(m, "Speedometer", m.settings.speedUnit, units);
            ImGui::TextDisabled("The same values as in the test menu: a change in either place shows in the other.");
            ImGui::TextDisabled("Changed here, they apply from the next start of the game.");
            ImGui::SeparatorText("In the game");
            const auto keys = [&](const char *id) {
                std::string text;
                for (const std::string &one : split_bindings(m.settings.controls.key[id]))
                    text += (text.empty() ? "" : " / ") + key_display_name(one);
                return text;
            };
            if (const std::string menu = keys("menu"); !menu.empty())
                ImGui::Text("%s opens these pages over the picture and pauses the game.", menu.c_str());
            if (const std::string quit = keys("quit"); !quit.empty())
                ImGui::Text("%s quits the game (Controls, Quit game: None turns this off).", quit.c_str());
            ImGui::TextUnformatted("F11 or Alt+Enter switches between fullscreen and window.");
        }

        void presetButton(Menu &m, const char *name, Settings::Preset preset, float scale)
        {
            // (das Preset, dem die Einstellungen gerade entsprechen, ist markiert)
            const bool active = m.settings.isPreset(preset);
            if (active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button(name, ImVec2(180 * scale, 34 * scale)))
                m.settings.applyPreset(preset), m.dirty = true;
            if (active)
                ImGui::PopStyleColor();
        }

        void windowSection(Menu &m)
        {
            Settings &s = m.settings;
            ImGui::SeparatorText("Window");
            static const char *const modes[] = {"Window", "Borderless window", "Fullscreen (borderless, desktop resolution)"};
            int mode = static_cast<int>(s.windowMode);
            if (combo(m, "Mode", mode, modes))
                s.windowMode = static_cast<PS2WindowMode>(mode);

            // Monitore kommen und gehen: zweimal in der Sekunde neu nachsehen
            static std::vector<PS2Monitor> monitors;
            static double listedAt = -1.0;
            if (listedAt < 0.0 || ImGui::GetTime() - listedAt > 0.5)
                monitors = ps2ListMonitors(), listedAt = ImGui::GetTime();
            if (!monitors.empty())
            {
                const int current = ps2FindMonitor(monitors, s.monitorDevice, s.monitor);
                if (ImGui::BeginCombo("Monitor", ps2MonitorLabel(monitors[static_cast<size_t>(current)], current).c_str()))
                {
                    for (int i = 0; i < static_cast<int>(monitors.size()); ++i)
                        if (ImGui::Selectable(ps2MonitorLabel(monitors[static_cast<size_t>(i)], i).c_str(), i == current))
                        {
                            s.monitor = i;
                            s.monitorDevice = monitors[static_cast<size_t>(i)].device;
                            m.dirty = true;
                        }
                    ImGui::EndCombo();
                }
            }

            ImGui::BeginDisabled(s.windowMode == PS2WindowMode::Fullscreen);
            struct Size
            {
                const char *name;
                int w, h;
            };
            static const Size sizes[] = {
                {"1024 x 768  (4:3)", 1024, 768}, {"1280 x 960  (4:3)", 1280, 960}, {"1600 x 1200 (4:3)", 1600, 1200},
                {"1280 x 720  (16:9)", 1280, 720}, {"1600 x 900  (16:9)", 1600, 900}, {"1920 x 1080 (16:9)", 1920, 1080},
                {"2560 x 1440 (16:9)", 2560, 1440}, {"3840 x 2160 (16:9)", 3840, 2160},
                {"1720 x 720  (21:9)", 1720, 720}, {"2560 x 1080 (21:9)", 2560, 1080}, {"3440 x 1440 (21:9)", 3440, 1440}};
            char current[64];
            std::snprintf(current, sizeof(current), "%d x %d", s.windowWidth, s.windowHeight);
            if (ImGui::BeginCombo("Window resolution", current))
            {
                for (const Size &size : sizes)
                    if (ImGui::Selectable(size.name, size.w == s.windowWidth && size.h == s.windowHeight))
                        s.windowWidth = size.w, s.windowHeight = size.h, m.dirty = true;
                ImGui::EndCombo();
            }
            ImGui::EndDisabled();
        }

        void pageVideo(Menu &m, float scale)
        {
            Settings &s = m.settings;
            ImGui::SeparatorText("Presets");
            presetButton(m, "Original", Settings::Original, scale);
            ImGui::SameLine();
            presetButton(m, "Modern", Settings::Modern, scale);
            help("Original: the cabinet's picture - 4:3 at 640x480, textures sampled as the console does. "
                 "Modern: the picture as wide as the screen, four times the resolution, the HUD at the screen's edges. "
                 "Window, monitor and VSync are left alone.");

            ImGui::SeparatorText("Renderer");
            static const char *const renderers[] = {"OpenGL (high resolution)", "CPU (software rasterizer)"};
            int renderer = s.highResolution ? 0 : 1;
            if (combo(m, "Renderer", renderer, renderers))
                s.highResolution = renderer == 0;
            help("OpenGL draws on the graphics card at the internal resolution below. The CPU renderer is the reference, always "
                 "640x480 in 4:3. Takes effect at the next start of the game.");
            if (m.inGame && s.highResolution != m.startedHighResolution)
                ImGui::TextColored(kWarning, "The renderer changes at the next start.");

            windowSection(m);
            const bool gpu = m.inGame ? m.startedHighResolution : s.highResolution;
            ImGui::BeginDisabled(!gpu);
            edited(m, ImGui::Checkbox("Integer scaling", &s.integerScale));
            help("The picture is shown at a whole multiple of 480 lines, with a border around it where the window is larger.");
            edited(m, ImGui::Checkbox("Smooth scaling to the window", &s.smoothOutput));
            ImGui::EndDisabled();
            edited(m, ImGui::Checkbox("Hide the mouse pointer over the game", &s.hideMouse));

            ImGui::SeparatorText("Aspect ratio and widescreen");
            ImGui::BeginDisabled(!gpu);
            static const char *const aspects[] = {"4:3 (original)", "16:9", "21:9", "As wide as the screen (up to 24:9)", "Stretch 4:3 to the window"};
            int aspect = static_cast<int>(s.aspect);
            if (combo(m, "Aspect ratio", aspect, aspects))
                s.aspect = static_cast<Aspect>(aspect);
            help("The wide pictures are real widescreen: they show more of the world at the sides instead of stretching the 4:3 picture.");
            static const char *const huds[] = {"Centre (4:3)", "Screen edges", "25% towards the edges", "50% towards the edges", "75% towards the edges"};
            int hud = static_cast<int>(s.hud);
            if (combo(m, "HUD placement", hud, huds))
                s.hud = static_cast<HudPlacement>(hud);
            help("Where the HUD sits on a wide picture: in the 4:3 centre, or spread towards the left and right edge (left items left, "
                 "right items right; what stands in the middle stays there).");

            ImGui::SeparatorText("Image quality");
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ImGui::SliderInt("Internal resolution", &s.internalScale, 1, 8, "%dx", ImGuiSliderFlags_AlwaysClamp));
            ImGui::SameLine();
            ImGui::TextDisabled("%d x %d", 640 * s.internalScale, 480 * s.internalScale);
            help("Multiple of the console's 640x480; wide pictures are wider by the same measure. Where it is finer than the window, the "
                 "picture is averaged down, which smooths every edge.");
            static const char *const filters[] = {"As the console (bilinear)", "Anisotropic 4x", "Anisotropic 16x"};
            int filter = s.anisotropy >= 16 ? 2 : s.anisotropy >= 4 ? 1 : 0;
            if (combo(m, "Texture filtering", filter, filters))
                s.anisotropy = filter == 2 ? 16 : filter == 1 ? 4 : 1;
            help("Anisotropic filtering keeps the road and walls sharp in the distance and calm in motion.");
            ImGui::EndDisabled();

            ImGui::SeparatorText("Frame pacing");
            edited(m, ImGui::Checkbox("VSync", &s.vsync));
            help("Pictures change at the display's refresh only, without tearing. The game always runs at its own 60 pictures a second.");
        }

        void pageAudio(Menu &m, float scale)
        {
            Settings &s = m.settings;
            edited(m, ImGui::Checkbox("Sound enabled", &s.sound));
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ImGui::SliderInt("Volume", &s.volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp));
            ImGui::SeparatorText("The game's sound options (test menu)");
            static const char *const attract[] = {"All the time", "Once every 4 cycles", "Completely off"};
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Sound in attract mode", s.attractSound, attract);
            edited(m, ImGui::Checkbox("Music while driving", &s.bgmInGame));
            edited(m, ImGui::Checkbox("Scream in attract mode", &s.scream));
            edited(m, ImGui::Checkbox("Police car siren", &s.siren));
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ImGui::SliderInt("Music volume", &s.bgmVolume, 0, 30, "%d", ImGuiSliderFlags_AlwaysClamp));
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ImGui::SliderInt("Effects volume", &s.effectsVolume, 0, 30, "%d", ImGuiSliderFlags_AlwaysClamp));
            ImGui::TextDisabled("The same values as in the test menu's SOUND OPTIONS; changed here, they apply from the next start.");
        }

        void pageOutputs(Menu &m, float scale)
        {
            Settings &s = m.settings;
            ImGui::TextWrapped("The cabinet's lamps and the wheel motor for lamp tools, sent the way MAME sends them.");
            static const char *const modes[] = {"Off", "Windows (MAMEOutput window - MameHooker)", "Network (TCP - Hook Of The Reaper)"};
            combo(m, "Output", s.outputMode, modes);
            ImGui::BeginDisabled(s.outputMode != 2);
            ImGui::SetNextItemWidth(160 * scale);
            edited(m, ImGui::InputInt("TCP port", &s.outputPort, 0, 0));
            s.outputPort = std::clamp(s.outputPort, 1, 65535);
            ImGui::EndDisabled();
            char game[64];
            std::snprintf(game, sizeof(game), "%s", s.outputGame.c_str());
            ImGui::SetNextItemWidth(260 * scale);
            if (edited(m, ImGui::InputText("Game name", game, sizeof(game))) && *game)
                s.outputGame = game;
            help("What the tools see as the running game. MAME's name for this game is thrild3j.");
            ImGui::SeparatorText("Outputs (named like the test menu's LAMP CHECK)");
            for (int i = 0; i < static_cast<int>(Output::Count); ++i)
                ImGui::BulletText("%s", outputName(static_cast<Output>(i)));
            ImGui::TextDisabled("Lamps are 0/1. WHEEL MOTOR is the signed force the game sends (-127..127, positive to the right).");
            if (m.inGame)
                ImGui::TextDisabled("A change here applies from the next start of the game.");
        }

        void pageNetwork(Menu &m, float scale)
        {
            Settings &s = m.settings;
            ImGui::TextWrapped("Linked play: up to four cabinets race each other, as in the arcade. One game is the host, the others join it.");
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.7f, 0.2f, 1));
            ImGui::TextWrapped("OPEN FOR TESTING: tested with several games on one PC, also with simulated internet lines. Everyone needs the same "
                               "version of Thrill Drive 3 Recomp.");
            ImGui::PopStyleColor();
            if (ImGui::Button("Copy the network log", ImVec2(220 * scale, 0)))
                ImGui::SetClipboardText(room::log_tail().c_str());
            help("network.log beside the programs: every step of a room and of the link, what the router answered, and every ten seconds the "
                 "link's counters. It can contain IP addresses: remove them before posting it anywhere public.");
            ImGui::SameLine();
            if (ImGui::Button("Write feedback on GitHub", ImVec2(240 * scale, 0)))
                room::open_in_browser(
                    "https://github.com/Endprodukt/thrill-drive-3-recomp/issues/new?title=Linked%20play%3A%20&body=%2A%2AOnline%20or%20local%20network%3A%2A%2A%20%0A"
                    "%2A%2ANumber%20of%20players%3A%2A%2A%20%0A%2A%2AWhat%20worked%3A%2A%2A%20%0A%2A%2AWhat%20did%20not%3A%2A%2A%20%0A");
            help("Opens your browser with a prepared report. Nothing is sent by itself.");
            if (m.inGame)
            {
                ImGui::SeparatorText("Now");
                const LinkStatus link = linkStatus();
                if (!link.mode)
                    ImGui::TextDisabled("No link in this game (off, or the port could not be opened: see the network log).");
                else
                {
                    ImGui::Text("This game: %s, cabinet %d", link.mode == 1 ? "host" : "joined", linkOwnId());
                    if (!link.problem.empty())
                        ImGui::TextColored(kWarning, "%s", link.problem.c_str());
                    if (link.mode == 2)
                        ImGui::TextColored(link.hostReached ? kGood : kWarning, "Host %s: %s", link.address.c_str(), link.hostReached ? "connected" : "not reached");
                    static const char *const phases[] = {"", "starting", "attract mode", "choosing course and car", "loading the race", "racing"};
                    for (int i = 1; i <= 4; ++i)
                        if (i != linkOwnId() && (link.mode == 1 || link.hostReached))
                        {
                            const LinkCabinet &c = link.cabinet[i];
                            if (!c.here)
                                ImGui::TextDisabled("Cabinet %d: not connected", i);
                            else
                                ImGui::TextColored(c.pingMs > 200 || c.lossPercent >= 10 ? kWarning : kGood, "Cabinet %d%s%s: ping %s, %d %% lost%s%s", i, c.name.empty() ? "" : " ", c.name.c_str(),
                                                   c.pingMs < 0 ? "not measured" : (std::to_string(c.pingMs) + " ms").c_str(), c.lossPercent, *phases[static_cast<int>(c.phase)] ? ", " : "",
                                                   phases[static_cast<int>(c.phase)]);
                        }
                    if (link.holdMs)
                        ImGui::TextDisabled("Uneven line: packets are held %d ms to even them out.", link.holdMs);
                }
            }
            else if (m.roomPage)
            {
                ImGui::SeparatorText("Online: players elsewhere");
                m.roomPage();
            }
            ImGui::SeparatorText("In the game");
            edited(m, ImGui::Checkbox("Connection notices in online play", &s.linkNotices));
            help("A box over the game's picture says what the connection does: connecting, a player has joined or left, what the others are "
                 "doing while you wait (choosing, loading), the host is not reached, a weak connection (ping above 200 ms or a tenth of the "
                 "packets lost), a connection that brings nothing.");
            edited(m, ImGui::Checkbox("Connection notices in the local network", &s.linkNoticesLan));
            help("The same notices for cabinets linked over the local network.");
            edited(m, ImGui::Checkbox("Show the ping all the time", &s.linkShowPing));
            help("The ping to the other players (there and back, the slowest of them) at the left edge of the game's picture during the whole linked game.");
            edited(m, ImGui::Checkbox("Even out a weak connection", &s.linkSmooth));
            help("Over the internet the other cars' positions arrive unevenly. With this on they are passed to the game at an even pace, held "
                 "back by as much as the line wavers (nothing on a steady line). Off: every packet at once. Applies from the next start of the game.");
            ImGui::SeparatorText("Local network: cabinets that stand together");
            ImGui::TextDisabled("A lasting setting: from then on the games link whenever they start, also without the launcher.");
            static const char *const modes[] = {"Off", "Host: the others join this PC", "Join a host"};
            combo(m, "This cabinet", s.linkMode, modes);
            ImGui::BeginDisabled(s.linkMode != 2);
            char address[128];
            std::snprintf(address, sizeof(address), "%s", s.linkAddress.c_str());
            ImGui::SetNextItemWidth(300 * scale);
            if (edited(m, ImGui::InputText("Host address", address, sizeof(address))))
                s.linkAddress = address;
            help("auto: the game looks for the host in the local network when it starts. Or the host PC's name or IP address.");
            ImGui::EndDisabled();
            ImGui::BeginDisabled(s.linkMode == 0);
            ImGui::SetNextItemWidth(160 * scale);
            edited(m, ImGui::InputInt("Port", &s.linkPort, 0, 0));
            s.linkPort = std::clamp(s.linkPort, 1, 65535);
            help("UDP, the same on all cabinets.");
            ImGui::EndDisabled();
            static const char *const ids[] = {"1", "2", "3", "4"};
            int id = s.networkId - 1;
            if (combo(m, "NETWORK ID of this cabinet", id, ids))
                s.networkId = id + 1;
            help("The test menu's NETWORK OPTIONS, NETWORK ID: a change in either place shows in the other. Each cabinet of a link needs a "
                 "different one (a room gives them by itself).");
            if (m.inGame)
                ImGui::TextDisabled("A change here applies from the next start of the game.");
            ImGui::TextDisabled("The race starts when a player presses start; the others can join during the GAME JOINING PERIOD.");
        }

        void pageAbout()
        {
            const auto line = [](const char *what, const char *text) {
                ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "%s", what);
                ImGui::Indent();
                ImGui::TextWrapped("%s", text);
                ImGui::Unindent();
            };
            ImGui::TextWrapped("Thrill Drive 3 for Windows");
            ImGui::SeparatorText("The game");
            line("Thrill Drive 3 (2005)", "Developed and published by Konami. All rights to the game, its name, artwork and data belong to their "
                                          "owners. This is a fan project and is not affiliated with or endorsed by them.");
            ImGui::SeparatorText("Made possible by");
            line("PS2Recomp", "GPL-3.0. The static recompiler and runtime this version is built on (github.com/ran-j/PS2Recomp).");
            line("MAME and PCSX2's Python 2 fork", "The knowledge of the arcade board.");
            line("Dear ImGui", "MIT licence. Copyright (c) 2014-2026 Omar Cornut. (these pages)");
            line("raylib, rlImGui", "zlib licence. Copyright (c) Ramon Santamaria, Jeffery Myers. (window, sound)");
            line("SDL3", "zlib licence. Copyright (c) 1997-2026 Sam Lantinga. (gamepads)");
        }
    }

    bool Menu::save()
    {
        const bool ok = settings.save(iniPath);
        if (ok && !configPath.empty())
            settings.writeGameConfig(configPath);
        if (ok && !networkPath.empty())
            writeNetworkId(networkPath, settings.networkId);
        if (ok)
            dirty = false;
        status = ok ? "Saved." : "Saving failed.";
        return ok;
    }

    void Menu::draw(float scale, uint64_t logo, float logoAspect)
    {
        static const char *const names[PageCount] = {"Home", "Video", "Audio", "Controls", "Outputs", "Network / Link", "About"};
        ImGui::BeginGroup();
        if (logo)
            ImGui::Image(static_cast<ImTextureID>(logo), ImVec2(250 * scale, 250 * scale / logoAspect));
        ImGui::BeginChild("nav", ImVec2(250 * scale, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
        if (!logo)
        {
            ImGui::TextDisabled("THRILL DRIVE 3");
            ImGui::Separator();
        }
        for (int i = 0; i < PageCount; ++i)
            if (!(inGame && i == Home) && ImGui::Selectable(names[i], page == i, 0, ImVec2(0, 30 * scale)))
                page = static_cast<Page>(i);

        // Die Knöpfe stehen unten
        const float height = 36 * scale, gap = ImGui::GetStyle().ItemSpacing.y;
        const float buttons = 3 * (height + gap) + ImGui::GetStyle().WindowPadding.y;
        ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - buttons - ImGui::GetTextLineHeightWithSpacing()));
        if (dirty)
            ImGui::TextColored(kWarning, "unsaved changes");
        else
            ImGui::TextDisabled("%s", status.c_str());
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.45f, 0.26f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.58f, 0.33f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.24f, 0.70f, 0.40f, 1));
        ImGui::BeginDisabled(!inGame && !canPlay);
        if (ImGui::Button(inGame ? "CONTINUE" : "PLAY", ImVec2(-1, height)))
            (inGame ? resume : play) = true;
        ImGui::EndDisabled();
        ImGui::PopStyleColor(3);
        if (ImGui::Button("SAVE", ImVec2(-1, height)))
            save();
        if (ImGui::Button(inGame ? "EXIT GAME" : "QUIT", ImVec2(-1, height)))
            quit = true;
        ImGui::EndChild();
        ImGui::EndGroup();
        ImGui::SameLine();
        ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
        switch (page)
        {
        case Home:
            pageHome(*this);
            break;
        case Video:
            pageVideo(*this, scale);
            break;
        case Audio:
            pageAudio(*this, scale);
            break;
        case Controls:
            controls.scale = scale;
            page_controls(controls);
            dirty |= controls.dirty;
            controls.dirty = false;
            break;
        case Outputs:
            pageOutputs(*this, scale);
            break;
        case Network:
            pageNetwork(*this, scale);
            break;
        default:
            pageAbout();
            break;
        }
        ImGui::EndChild();
        busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsAnyItemActive() || controls.cap != ControlsPage::Cap::None;
    }

    void applyMenuStyle(float scale)
    {
        ImGuiStyle &st = ImGui::GetStyle();
        st = ImGuiStyle();
        ImGui::StyleColorsDark(&st);
        st.WindowRounding = 0;
        st.FrameRounding = st.GrabRounding = st.TabRounding = st.ChildRounding = 4;
        st.FramePadding = ImVec2(8, 5);
        st.ItemSpacing = ImVec2(8, 7);
        ImVec4 *c = st.Colors;
        c[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.10f, 0.12f, 0); // das Bild dahinter bleibt zu sehen
        c[ImGuiCol_ChildBg] = ImVec4(0.09f, 0.10f, 0.13f, 0.80f);
        c[ImGuiCol_PopupBg] = ImVec4(0.09f, 0.10f, 0.12f, 0.97f);
        c[ImGuiCol_Border] = ImVec4(0.45f, 0.55f, 0.75f, 0.35f);
        c[ImGuiCol_Button] = ImVec4(0.20f, 0.24f, 0.32f, 1);
        c[ImGuiCol_ButtonHovered] = ImVec4(0.27f, 0.36f, 0.52f, 1);
        c[ImGuiCol_ButtonActive] = ImVec4(0.33f, 0.46f, 0.70f, 1);
        c[ImGuiCol_Header] = ImVec4(0.22f, 0.30f, 0.45f, 1);
        c[ImGuiCol_HeaderHovered] = ImVec4(0.28f, 0.38f, 0.56f, 1);
        c[ImGuiCol_FrameBg] = ImVec4(0.15f, 0.17f, 0.21f, 0.90f);
        c[ImGuiCol_TableRowBg] = ImVec4(0.10f, 0.11f, 0.14f, 0.55f);
        c[ImGuiCol_TableRowBgAlt] = ImVec4(0.16f, 0.18f, 0.22f, 0.55f);
        c[ImGuiCol_CheckMark] = ImVec4(0.45f, 0.75f, 1.0f, 1);
        c[ImGuiCol_SliderGrab] = ImVec4(0.40f, 0.65f, 0.95f, 1);
        c[ImGuiCol_PlotHistogram] = ImVec4(0.30f, 0.60f, 0.95f, 1);
        st.ScaleAllSizes(scale);
    }

    void drawLoading(uint64_t picture, float pictureAspect, float width, float height, const char *text, const char *hint, float progress)
    {
        ImDrawList &list = *ImGui::GetForegroundDrawList();
        const ImVec2 at = ImGui::GetMainViewport()->Pos;
        ImFont *font = ImGui::GetFont();
        const float size = std::max(16.0f, height / 36.0f), strip = size * 4.2f, middle = at.x + width * 0.5f;
        list.AddRectFilled(at, ImVec2(at.x + width, at.y + height), IM_COL32(8, 10, 14, 255));
        if (picture)
        {
            const float space = height - strip, w = std::min(width, space * pictureAspect), h = w / pictureAspect;
            const ImVec2 from(middle - w * 0.5f, at.y + (space - h) * 0.5f);
            list.AddImage(static_cast<ImTextureID>(picture), from, ImVec2(from.x + w, from.y + h));
        }
        float y = at.y + height - strip + size * 0.5f;
        const auto line = [&](const char *words, float lineSize, ImU32 color) {
            list.AddText(font, lineSize, ImVec2(middle - font->CalcTextSizeA(lineSize, FLT_MAX, 0.0f, words).x * 0.5f, y), color, words);
            y += lineSize * 1.35f;
        };
        line(text, size, IM_COL32_WHITE);
        line(hint, size * 0.7f, IM_COL32(200, 200, 200, 255));
        const float half = width * 0.3f, bar = size * 0.4f;
        y += size * 0.25f;
        float from = 0.0f, to = std::min(progress, 1.0f);
        if (progress < 0.0f)
        {
            const float run = static_cast<float>(std::fmod(ImGui::GetTime() * 0.6, 1.0)) * 1.25f;
            from = std::max(0.0f, run - 0.25f), to = std::min(1.0f, run);
        }
        list.AddRectFilled(ImVec2(middle - half, y), ImVec2(middle + half, y + bar), IM_COL32(45, 50, 62, 255), bar * 0.3f);
        list.AddRectFilled(ImVec2(middle - half + 2.0f * half * from, y), ImVec2(middle - half + 2.0f * half * to, y + bar), IM_COL32(41, 115, 66, 255), bar * 0.3f);
    }
}
