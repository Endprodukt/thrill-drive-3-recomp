// Aufbau, Farben und Bedienelemente wie im MidV Recomp Launcher.
#include "td3_menu.h"
#include "td3_console_ui.h"
#include "td3_link.h"
#include "td3_texdump.h"
#include "td3_outputs.h"
#include "td3_room.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace td3
{
    namespace
    {
        const char *const kPageNames[Menu::PageCount] = {"Home", "Video", "Audio", "Controls", "Outputs", "Network / Link", "About"};
        const ImVec4 kWarning(1.0f, 0.8f, 0.3f, 1.0f), kGood(0.55f, 0.9f, 0.55f, 1.0f);

        bool edited(Menu &m, bool changed)
        {
            if (changed)
                m.dirty = true;
            if (changed && console::on)
                console::play(console::Sound::Value);
            return changed;
        }

        template <size_t N>
        bool combo(Menu &m, const char *label, int &value, const char *const (&items)[N])
        {
            return edited(m, ui::Combo(label, &value, items, static_cast<int>(N)));
        }

        void help(const char *text) { ui::Help(text); }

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
            help("How hard the cabinet's belt tightens. Whether you count as belted does not depend on it.");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            combo(m, "Speedometer", m.settings.speedUnit, units);
            ImGui::TextDisabled("The same values as in the test menu: a change in either place shows in the other.");
            ImGui::TextDisabled("Changed here, they apply from the next start of the game.");
            ImGui::SeparatorText("In the game");
            edited(m, ImGui::Checkbox("Seat belt always fastened", &m.settings.beltAlways));
            help("On: the seat belt button does nothing. Off: it fastens and releases the belt. Without the belt an accident costs more condition and makes you dizzy, the Drive-Thru food helps less, and you can be fined.");
            edited(m, ImGui::Checkbox("Traffic appears farther away", &m.settings.earlyTraffic));
            help("On: other cars are on the road well before you can see them clearly, instead of popping up 100 to 250 m ahead. You still meet them where the original puts them. Off: as in the original. Linked games always use the original's timing.");
            const auto keys = [&](const char *id) {
                std::string text;
                for (const std::string &one : split_bindings(m.settings.controls.key[id]))
                    text += (text.empty() ? "" : " / ") + key_display_name(one);
                return text;
            };
            if (const std::string menu = keys("menu"); !menu.empty())
                ImGui::Text("%s, or Home on a gamepad, pauses the game and opens its menu with these settings.", menu.c_str());
            if (const std::string quit = keys("quit"); !quit.empty())
                ImGui::Text("%s quits the game (Controls, Quit game: None turns this off).", quit.c_str());
            ImGui::TextUnformatted("F11 or Alt+Enter switches between fullscreen and window.");
        }

        bool choiceButton(const char *name, bool active, float width, float scale)
        {
            if (active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            const bool pressed = ImGui::Button(name, ImVec2(width, 34 * scale));
            if (active)
                ImGui::PopStyleColor();
            return pressed;
        }

        void presetButton(Menu &m, const char *name, Settings::Preset preset, float scale)
        {
            // (das Preset, dem die Einstellungen gerade entsprechen, ist markiert)
            if (choiceButton(name, m.settings.isPreset(preset), 150 * scale, scale))
                m.settings.applyPreset(preset), m.settings.autoDetail = false, m.dirty = true; // chosen by hand
        }

        void windowSection(Menu &m)
        {
            Settings &s = m.settings;
            ui::SeparatorText("Window");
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
                if (ui::BeginCombo("Monitor", ps2MonitorLabel(monitors[static_cast<size_t>(current)], current).c_str()))
                {
                    for (int i = 0; i < static_cast<int>(monitors.size()); ++i)
                        if (ImGui::Selectable(ps2MonitorLabel(monitors[static_cast<size_t>(i)], i).c_str(), i == current))
                        {
                            s.monitor = i;
                            s.monitorDevice = monitors[static_cast<size_t>(i)].device;
                            m.dirty = true;
                        }
                    ui::EndCombo();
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
            if (ui::BeginCombo("Window resolution", current))
            {
                for (const Size &size : sizes)
                    if (ImGui::Selectable(size.name, size.w == s.windowWidth && size.h == s.windowHeight))
                        s.windowWidth = size.w, s.windowHeight = size.h, m.dirty = true;
                ui::EndCombo();
            }
            ImGui::EndDisabled();
        }

        bool gpuDraws(const Menu &m) { return m.inGame ? m.startedHighResolution : m.settings.highResolution; }

        void videoPicture(Menu &m, float scale)
        {
            Settings &s = m.settings;
            ui::SeparatorText("Presets");
            {
                struct Choice
                {
                    const char *name, *about;
                };
                static const Choice choices[Settings::PresetCount] = {
                    {"Native", "The cabinet's own picture: 4:3 at 640x480, textures sampled as the console does, the HUD where it was, "
                               "nothing added."},
                    {"Native High", "The original game with its original graphics and no added effects, only cleaner: four times the "
                                    "resolution, sharp textures at flat angles, smoothed edges, the picture as wide as the screen."},
                    {"Upgraded Low", "Adds the new effects that cost little: glow, colour grading, a little rain, drops and wipers on the "
                                     "windscreen, fog, sun glare, sparks and motion streaks. Twice the resolution. No added light, shadows "
                                     "or reflections. For graphics built into the processor."},
                    {"Upgraded Medium", "Everything of Low at full amount, and with it lamps and headlights that light the scene, soft "
                                        "shadows and reflections on road and bonnet, at low quality. Three times the resolution. For a "
                                        "mid-range graphics card."},
                    {"Upgraded High", "All effects at their intended quality and four times the resolution. For a strong graphics card."}};
                if (console::on)
                {
                    // (eine Zeile, links und rechts gehen durch die Vorlagen; daneben steht, was die gewählte tut)
                    const char *names[Settings::PresetCount + 1] = {"Custom"};
                    int now = 0;
                    for (int i = 0; i < Settings::PresetCount; ++i)
                    {
                        names[i + 1] = choices[i].name;
                        if (s.isPreset(static_cast<Settings::Preset>(i)))
                            now = i + 1;
                    }
                    if (edited(m, ui::Combo("Preset", &now, names, Settings::PresetCount + 1)) && now)
                        s.applyPreset(static_cast<Settings::Preset>(now - 1)), s.autoDetail = false;
                    help(now ? choices[now - 1].about : "The settings below are your own and match none of the presets.");
                }
                for (int i = 0; i < Settings::PresetCount && !console::on; ++i)
                {
                    if (i)
                        ui::SameLine();
                    presetButton(m, choices[i].name, static_cast<Settings::Preset>(i), scale);
                    if (ImGui::IsItemHovered() && ImGui::BeginTooltip())
                    {
                        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
                        ImGui::TextUnformatted(choices[i].about);
                        ImGui::PopTextWrapPos();
                        ImGui::EndTooltip();
                    }
                }
                if (!console::on)
                    help("Native shows the game as the cabinet did. Native High keeps that look at a high resolution. The Upgraded presets add "
                     "light, weather and the other new effects in three steps of work for the graphics card; the effects need the Vulkan "
                     "renderer. Hover over a preset to see what it does. Every setting can also be changed by itself further down; then "
                     "no preset is marked. Window, monitor and VSync are left alone.");
                const bool vulkan = m.inGame ? m.startedHighResolution && m.startedVulkan : s.highResolution && s.vulkan;
                ImGui::BeginDisabled(!vulkan);
                if (edited(m, ui::Checkbox("Choose for this computer", &s.autoDetail)) && s.autoDetail)
                    s.measuredCard.clear();
                help("The game measures in the next race what the computer can do and picks the highest detail that leaves enough "
                     "reserve for 60 pictures a second. It takes a second or two and happens once per graphics card. Changing the detail "
                     "yourself turns this off. Needs the Vulkan renderer.");
                if (s.autoDetail && vulkan)
                {
                    ui::SameLine();
                    if (s.measuredCard.empty())
                        ImGui::TextDisabled("measures in the next race");
                    else if (ui::Button("Measure again"))
                        s.measuredCard.clear(), m.dirty = true;
                }
                ImGui::EndDisabled();
            }

            ui::SeparatorText("Renderer");
#ifdef __ANDROID__ // kein Vulkan
            static const char *const renderers[] = {"OpenGL ES (high resolution)", "CPU (software rasterizer)"};
            int renderer = s.highResolution ? 0 : 1;
            if (combo(m, "Renderer", renderer, renderers))
                s.highResolution = renderer == 0;
            help("OpenGL ES draws on the graphics chip at the internal resolution below. The CPU renderer is the reference, always "
                 "640x480 in 4:3. Takes effect at the next start of the game.");
#else
            static const char *const renderers[] = {"OpenGL (high resolution)", "Vulkan (high resolution)", "CPU (software rasterizer)"};
            int renderer = !s.highResolution ? 2 : s.vulkan ? 1 : 0;
            if (combo(m, "Renderer", renderer, renderers))
                s.highResolution = renderer != 2, s.vulkan = renderer == 1;
            help("OpenGL and Vulkan draw the same picture on the graphics card at the internal resolution below. Vulkan needs a card and "
                 "driver with Vulkan 1.3; without them the game uses OpenGL. The CPU renderer is the reference, always "
                 "640x480 in 4:3. Takes effect at the next start of the game.");
#endif
            if (m.inGame && (s.highResolution != m.startedHighResolution || (s.highResolution && s.vulkan != m.startedVulkan)))
                ImGui::TextColored(kWarning, "The renderer changes at the next start.");

            windowSection(m);
            const bool gpu = gpuDraws(m);
            ImGui::BeginDisabled(!gpu);
            edited(m, ui::Checkbox("Integer scaling", &s.integerScale));
            help("The picture is shown at a whole multiple of 480 lines, with a border around it where the window is larger.");
            edited(m, ui::Checkbox("Smooth scaling to the window", &s.smoothOutput));
            ImGui::EndDisabled();
            edited(m, ui::Checkbox("Hide the mouse pointer over the game", &s.hideMouse));

            ui::SeparatorText("Aspect ratio and widescreen");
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

            ui::SeparatorText("Image quality");
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ui::SliderInt("Internal resolution", &s.internalScale, 1, 8, "%dx", ImGuiSliderFlags_AlwaysClamp));
            if (!console::on)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("%d x %d", 640 * s.internalScale, 480 * s.internalScale);
            }
            help("Multiple of the console's 640x480; wide pictures are wider by the same measure. Where it is finer than the window, the "
                 "picture is averaged down, which smooths every edge.");
            static const char *const filters[] = {"As the console (bilinear)", "Anisotropic 4x", "Anisotropic 16x"};
            int filter = s.anisotropy >= 16 ? 2 : s.anisotropy >= 4 ? 1 : 0;
            if (combo(m, "Texture filtering", filter, filters))
                s.anisotropy = filter == 2 ? 16 : filter == 1 ? 4 : 1;
            help("Anisotropic filtering keeps the road and walls sharp in the distance and calm in motion.");
            ImGui::EndDisabled();
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ui::SliderInt("Sun glare", &s.sunGlare, 0, 100, s.sunGlare == 0 ? "Off" : "%d%%", ImGuiSliderFlags_AlwaysClamp, 5));
            help("How strongly the game's own sun dazzles when you drive towards it. 100% is the arcade's picture.");
        }

        void videoEffects(Menu &m, float scale)
        {
            Settings &s = m.settings;
            ui::SeparatorText("Advanced: light and effects (Vulkan)");
            ImGui::BeginDisabled(!(gpuDraws(m) && (m.inGame ? m.startedVulkan : s.vulkan)));
            const auto strength = [&](const char *name, int &value, const char *text)
            {
                ImGui::SetNextItemWidth(300 * scale);
                edited(m, ui::SliderInt(name, &value, 0, 200, value == 0 ? "Off" : "%d%%", ImGuiSliderFlags_AlwaysClamp, 5));
                help(text);
            };
            strength("Light", s.light, "Lamps, brake lights, sparks and bright surfaces light the road, walls and cars around them.");
            strength("Soft shadows", s.shadows, "Darkens where little light gets in: under cars, along kerbs and walls, in corners.");
            strength("Reflections", s.reflections, "The road mirrors lights, cars and buildings: strongly when it rains, a little when it is dry.");
            strength("Colour", s.colour, "More contrast and stronger colours.");
            edited(m, ui::Checkbox("Smooth edges", &s.smoothEdges));
            help("Smooths the steps along edges. Little to see where the internal resolution is far above the window's.");
            static const char *const levels[] = {"Off", "Low", "Medium", "High"};
            const auto quality = [&](const char *name, int &value, const char *text)
            {
                static const char *const qualities[] = {"Low", "Medium", "High"};
                int index = value - 1;
                ImGui::SetNextItemWidth(300 * scale);
                if (combo(m, name, index, qualities))
                    value = index + 1;
                help(text);
            };
            quality("Shadow and light quality", s.shadowQuality, "How finely soft shadows and the light of bright surfaces are worked out. Low is grainier and faster.");
            quality("Reflection quality", s.reflectionQuality, "How precisely the road's reflections follow what they mirror. Low is faster and coarser at the edges of things.");
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Rain drops", s.rain, levels);
            help("Falling drops in front of a rainy scene that bend the picture behind them and catch the light. The game's own streaks of rain stay.");
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Drops on the windscreen", s.windscreen, levels);
            help("Seen from inside the car in the rain: drops gather on the glass, show the road upside down and run up the screen at speed. They replace the game's dark spots.");
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Mist", s.fog, levels);
            help("Where the game has fog: mist that lies thicker over the ground and drifts in patches, with the lamps and your headlights shining into it.");
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Sun", s.sun, levels);
            help("A bright sky glares past the edges of houses and trees and sends rays through them. At dawn and dusk the low sun warms what it reaches and glints on the road, and a thin mist takes the colour of the sky. Needs Glow; the warm light needs Light.");
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Sparks and debris", s.debris, levels);
            help("Your car throws sparks where it scrapes along a wall or another car. A crash adds a burst of sparks, splinters of glass and, when it is a hard one, smoke.");
            static const char *const wipers[] = {"Off", "Slow", "Fast"};
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Wipers", s.wiper, wipers);
            help("Two blades sweep the drops off the windscreen. Without them the glass stays wet and blurred.");
            if (s.wiper && ui::TreeNode("Wiper position and size"))
            {
                ui::Checkbox("Show both end positions", &s.wiperPreview);
                help("Draws the blades where they rest and where they turn back, so they can be placed while the game is paused. In the rain, seen from inside the car.");
                const auto place = [&](const char *name, int &value, int low, int high)
                {
                    ImGui::SetNextItemWidth(300 * scale);
                    edited(m, ui::SliderInt(name, &value, low, high, "%d", ImGuiSliderFlags_AlwaysClamp));
                };
                place("Left wiper: left / right", s.wiperX[0], -700, 700);
                place("Left wiper: height", s.wiperY[0], 200, 520);
                place("Left wiper: length", s.wiperLength[0], 100, 900);
                place("Right wiper: left / right", s.wiperX[1], -700, 700);
                place("Right wiper: height", s.wiperY[1], 200, 520);
                place("Right wiper: length", s.wiperLength[1], 100, 900);
                place("Resting angle", s.wiperRest, -30, 210);
                place("Turning angle", s.wiperEnd, -30, 210);
                help("In degrees: 0 points right, 90 up, 180 left. Left / right counts from the middle of the picture, height from its top, in the game's 640 x 480 pixels. The values are for a right-hand drive car in a 21:9 picture; other cockpits and picture shapes follow from them by themselves, and in a left-hand drive car everything is mirrored.");
                place("Width", s.wiperWidth, 2, 80);
                if (ui::Button("Reset wipers"))
                {
                    const Settings fresh;
                    std::copy(fresh.wiperX, fresh.wiperX + 2, s.wiperX), std::copy(fresh.wiperY, fresh.wiperY + 2, s.wiperY), std::copy(fresh.wiperLength, fresh.wiperLength + 2, s.wiperLength);
                    s.wiperRest = fresh.wiperRest, s.wiperEnd = fresh.wiperEnd, s.wiperWidth = fresh.wiperWidth, m.dirty = true;
                }
                ImGui::TreePop();
            }
            else
                s.wiperPreview = false;
            static constexpr int kBloom[] = {0, 50, 100, 170};
            int bloom = 0;
            for (int i = 1; i < 4; ++i)
                if (std::abs(s.glow - kBloom[i]) < std::abs(s.glow - kBloom[bloom]))
                    bloom = i;
            ImGui::SetNextItemWidth(300 * scale);
            if (combo(m, "Bloom", bloom, levels))
                s.glow = kBloom[bloom];
            help("Lamps, signs and very bright places shine beyond their edges.");
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Speed blur", s.speedBlur, levels);
            help("The faster you drive, the more the sides of the picture run into streaks. The road ahead and your own car stay sharp.");
            ImGui::EndDisabled();
        }

        void videoTextures(Menu &m)
        {
            Settings &s = m.settings;
            const bool gpu = gpuDraws(m);
            ui::SeparatorText("Textures");
            ImGui::BeginDisabled(!gpu);
            edited(m, ui::Checkbox("Use texture packs", &s.texturePacks));
            help("Pictures in the folder textures\\replace (beside the programs) are drawn in place of the game's textures: PNG files "
                 "named like the exported ones, of any size, loose, in subfolders or inside ZIP files. Put a pack there as it is.");
            edited(m, ui::Checkbox("Export textures while playing", &s.exportTextures));
            help("Writes every texture the game draws to textures\\dump as tex_<number>.png, each once; pictures.txt lists them. "
                 "Drive through what you want to export, then turn this off again. Videos are left out.");
            {
                const TextureDumpState dump = textureDumpState();
                ImGui::BeginDisabled(dump.running);
                if (ui::Button("Export all textures now"))
                    textureDumpStart();
                ImGui::EndDisabled();
                help("Writes all textures of the game data to textures\\dump at once, without playing, under the same names. files.txt "
                     "there says which game file each one comes from. The game's videos are sequences of textures and go to "
                     "textures\\dump\\video. Takes about a minute and 400 MB.");
                if (dump.running)
                {
                    ui::SameLine();
                    ImGui::TextDisabled("%d textures ...", dump.textures);
                }
                else if (dump.finished)
                {
                    ImGui::TextDisabled("%s", dump.message.c_str());
                }
            }
            if (m.inGame && gpu)
            {
                if (s.texturePacks)
                {
                    if (ui::Button("Read the packs again"))
                        m.rescanTextures = true;
                    help("After you have put a pack into textures\\replace or changed a picture while the game runs.");
                }
                if (!m.texturesInfo.empty())
                    ImGui::TextDisabled("%s", m.texturesInfo.c_str());
            }
            ImGui::EndDisabled();
        }

        void videoPacing(Menu &m)
        {
            ui::SeparatorText("Frame pacing");
            edited(m, ui::Checkbox("VSync", &m.settings.vsync));
            help("Pictures change at the display's refresh only, without tearing. The game always runs at its own 60 pictures a second.");
        }

        void pageVideo(Menu &m, float scale)
        {
            Settings &s = m.settings;
            const Settings::Detail detail = s.detail();
            if (console::on)
            {
                static const char *const parts[] = {"Picture", "Effects", "Textures"};
                console::tabs(parts, 3, m.panel.videoPart);
                if (m.panel.videoPart != 1)
                    s.wiperPreview = false;
            }
            const auto shown = [&](int part) { return !console::on || m.panel.videoPart == part; };
            if (shown(0))
                videoPicture(m, scale);
            if (shown(1))
                videoEffects(m, scale);
            if (shown(2))
                videoTextures(m);
            if (shown(0))
                videoPacing(m);
            if (s.detail() != detail)
                s.autoDetail = false; // chosen by hand
        }

        void pageAudio(Menu &m, float scale)
        {
            Settings &s = m.settings;
            edited(m, ui::Checkbox("Sound enabled", &s.sound));
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ui::SliderInt("Volume", &s.volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp, 5));
            edited(m, ui::Checkbox("Sounds in the game's menu", &s.menuSounds));
            help("Short tones when you move through the pause menu, as loud as the volume above.");
            ui::SeparatorText("The game's sound options (test menu)");
            static const char *const attract[] = {"All the time", "Once every 4 cycles", "Completely off"};
            ImGui::SetNextItemWidth(300 * scale);
            combo(m, "Sound in attract mode", s.attractSound, attract);
            edited(m, ui::Checkbox("Music while driving", &s.bgmInGame));
            edited(m, ui::Checkbox("Scream in attract mode", &s.scream));
            edited(m, ui::Checkbox("Police car siren", &s.siren));
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ui::SliderInt("Music volume", &s.bgmVolume, 0, 30, "%d", ImGuiSliderFlags_AlwaysClamp));
            ImGui::SetNextItemWidth(300 * scale);
            edited(m, ui::SliderInt("Effects volume", &s.effectsVolume, 0, 30, "%d", ImGuiSliderFlags_AlwaysClamp));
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
            edited(m, ui::InputInt("TCP port", &s.outputPort));
            s.outputPort = std::clamp(s.outputPort, 1, 65535);
            ImGui::EndDisabled();
            char game[64];
            std::snprintf(game, sizeof(game), "%s", s.outputGame.c_str());
            ImGui::SetNextItemWidth(260 * scale);
            if (edited(m, ui::InputText("Game name", game, sizeof(game))) && *game)
                s.outputGame = game;
            help("What the tools see as the running game. MAME's name for this game is thrild3j.");
            ui::SeparatorText("Outputs (named like the test menu's LAMP CHECK)");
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
            if (ui::Button("Copy the network log", ImVec2(220 * scale, 0)))
                ImGui::SetClipboardText(room::log_tail().c_str());
            help("network.log beside the programs: every step of a room and of the link, what the router answered, and every ten seconds the "
                 "link's counters. It can contain IP addresses: remove them before posting it anywhere public.");
            ui::SameLine();
            if (ui::Button("Write feedback on GitHub", ImVec2(240 * scale, 0)))
                room::open_in_browser(
                    "https://github.com/Endprodukt/thrill-drive-3-recomp/issues/new?title=Linked%20play%3A%20&body=%2A%2AOnline%20or%20local%20network%3A%2A%2A%20%0A"
                    "%2A%2ANumber%20of%20players%3A%2A%2A%20%0A%2A%2AWhat%20worked%3A%2A%2A%20%0A%2A%2AWhat%20did%20not%3A%2A%2A%20%0A");
            help("Opens your browser with a prepared report. Nothing is sent by itself.");
            if (m.inGame)
            {
                ui::SeparatorText("Now");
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
                ui::SeparatorText("Online: players elsewhere");
                m.roomPage();
            }
            ui::SeparatorText("In the game");
            edited(m, ui::Checkbox("Connection notices in online play", &s.linkNotices));
            help("A box over the game's picture says what the connection does: connecting, a player has joined or left, what the others are "
                 "doing while you wait (choosing, loading), the host is not reached, a weak connection (ping above 200 ms or a tenth of the "
                 "packets lost), a connection that brings nothing.");
            edited(m, ui::Checkbox("Connection notices in the local network", &s.linkNoticesLan));
            help("The same notices for cabinets linked over the local network.");
            edited(m, ui::Checkbox("Show the ping all the time", &s.linkShowPing));
            help("The ping to the other players (there and back, the slowest of them) at the left edge of the game's picture during the whole linked game.");
            edited(m, ui::Checkbox("Even out a weak connection", &s.linkSmooth));
            help("Over the internet the other cars' positions arrive unevenly. With this on they are passed to the game at an even pace, held "
                 "back by as much as the line wavers (nothing on a steady line). Off: every packet at once. Applies from the next start of the game.");
            ui::SeparatorText("Local network: cabinets that stand together");
            ImGui::TextDisabled("A lasting setting: from then on the games link whenever they start, also without the launcher.");
            static const char *const modes[] = {"Off", "Host: the others join this PC", "Join a host"};
            combo(m, "This cabinet", s.linkMode, modes);
            ImGui::BeginDisabled(s.linkMode != 2);
            char address[128];
            std::snprintf(address, sizeof(address), "%s", s.linkAddress.c_str());
            ImGui::SetNextItemWidth(300 * scale);
            if (edited(m, ui::InputText("Host address", address, sizeof(address))))
                s.linkAddress = address;
            help("auto: the game looks for the host in the local network when it starts. Or the host PC's name or IP address.");
            ImGui::EndDisabled();
            ImGui::BeginDisabled(s.linkMode == 0);
            ImGui::SetNextItemWidth(160 * scale);
            edited(m, ui::InputInt("Port", &s.linkPort));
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
#ifdef _WIN32
            ImGui::TextWrapped("Thrill Drive 3 for Windows");
#elif defined(__ANDROID__)
            ImGui::TextWrapped("Thrill Drive 3 for Android");
#else
            ImGui::TextWrapped("Thrill Drive 3 for Linux");
#endif
            ui::SeparatorText("The game");
            line("Thrill Drive 3 (2005)", "Developed and published by Konami. All rights to the game, its name, artwork and data belong to their "
                                          "owners. This is a fan project and is not affiliated with or endorsed by them.");
            ui::SeparatorText("Made possible by");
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

    void Menu::drawPage(float scale)
    {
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
    }

    void Menu::draw(float scale, uint64_t logo, float logoAspect)
    {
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
            if (!(inGame && i == Home) && ImGui::Selectable(kPageNames[i], page == i, 0, ImVec2(0, 30 * scale)))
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
        drawPage(scale);
        ImGui::EndChild();
        busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsAnyItemActive() || controls.cap != ControlsPage::Cap::None;
    }

    void Menu::openPanel()
    {
        const int part = panel.videoPart;
        panel = {};
        panel.videoPart = part;
        console::play(console::Sound::Open);
    }

    bool Menu::panelBack()
    {
        console::play(console::Sound::Back);
        if (!panel.inPage && !panel.leaving)
            return false;
        settings.wiperPreview = false;
        if (dirty)
            save();
        panel.focusNext = 1;
        return true;
    }

    // Das Menü im Spiel, wie auf einer Konsole (nach draw_console im MidV Recomp): von rechts fährt eine Tafel herein, zuerst
    // mit der Liste der Seiten. Bestätigen öffnet eine Seite, die Tafel wird breiter und zeigt eine Einstellung je Zeile
    // (td3_console_ui.h), Zurück führt wieder zur Liste. Links stehen das Logo und die Erklärung zur Zeile, unten die Tasten.
    void Menu::drawPanel(float scale, uint64_t logo, float logoAspect)
    {
        Panel &p = panel;
        const ImGuiViewport *view = ImGui::GetMainViewport();
        const ImVec2 o = view->Pos;
        const float W = view->Size.x, H = view->Size.y, height = H - console::barHeight(), dt = ImGui::GetIO().DeltaTime;
        ImDrawList *under = ImGui::GetBackgroundDrawList();
        console::help.clear();
        console::beginFrame();

        // Töne für das, was seit dem letzten Bild geschah; hat das Menü den Zeiger selbst gesetzt, ist das kein Schritt
        const ImGuiContext &g = *GImGui;
        if (p.quiet > 0)
            --p.quiet;
        else if (p.lastLine && g.NavId && g.NavId != p.lastLine && g.NavCursorVisible)
            console::play(console::Sound::Move);
        p.lastLine = g.NavId;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
            (ImGui::IsMouseClicked(0) && g.HoveredIdPreviousFrame))
            console::play(console::Sound::Select);

        // Liste oder Seite; die Breite folgt nach
        const int focus = p.focusNext;
        p.focusNext = 0;
        if (focus)
            p.quiet = 3;
        if (focus == 1)
            p.inPage = p.leaving = false;
        else if (focus == 2)
            p.pageIn = p.inPage ? p.pageIn : 0.0f, p.inPage = true;
        const float listWidth = std::min(W, std::max(W * 0.30f, 380 * scale)), pageWidth = std::min(W, std::clamp(W * 0.62f, 620 * scale, 760 * scale));
        const float want = p.inPage ? pageWidth : listWidth;
        p.width = p.width <= 0 ? want : p.width + (want - p.width) * std::min(1.0f, dt * 16.0f);
        if (std::fabs(want - p.width) < 1.0f)
            p.width = want;
        p.in = std::min(1.0f, p.in + dt / 0.22f);
        p.pageIn = std::min(1.0f, p.pageIn + dt / 0.16f);
        const float in = 1.0f - std::pow(1.0f - p.in, 3.0f), left = W - p.width * in, x = o.x + left;
        // (zum Einrichten der Wischer bleibt die Scheibe hinter der Tafel zu sehen)
        const float solid = settings.wiperPreview ? 0.5f : 0.94f;
        if (!settings.wiperPreview)
        {
            under->AddRectFilled(o, ImVec2(o.x + W, o.y + H), IM_COL32(6, 8, 12, static_cast<int>(110 * in)));
            under->AddRectFilledMultiColor(ImVec2(x - 60 * scale, o.y), ImVec2(x, o.y + height), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 150), IM_COL32(0, 0, 0, 150), IM_COL32(0, 0, 0, 0));
        }

        const std::pair<ImGuiCol, ImVec4> colours[] = {
            {ImGuiCol_WindowBg, ImVec4(0.035f, 0.05f, 0.09f, solid)}, {ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0)}, {ImGuiCol_PopupBg, ImVec4(0.05f, 0.07f, 0.11f, 0.98f)},
            {ImGuiCol_Text, ImVec4(0.95f, 0.96f, 0.98f, 1)}, {ImGuiCol_Border, ImVec4(1.0f, 0.72f, 0.14f, 0.55f)}, {ImGuiCol_Separator, ImVec4(1.0f, 0.72f, 0.14f, 0.35f)},
            {ImGuiCol_Button, ImVec4(0.15f, 0.18f, 0.26f, 1)}, {ImGuiCol_ButtonHovered, ImVec4(0.56f, 0.40f, 0.09f, 1)}, {ImGuiCol_ButtonActive, ImVec4(0.85f, 0.61f, 0.12f, 1)},
            {ImGuiCol_Header, ImVec4(0.46f, 0.33f, 0.08f, 0.90f)}, {ImGuiCol_HeaderHovered, ImVec4(0.60f, 0.43f, 0.10f, 0.95f)}, {ImGuiCol_HeaderActive, ImVec4(0.80f, 0.58f, 0.12f, 1)},
            {ImGuiCol_FrameBg, ImVec4(0.10f, 0.12f, 0.18f, 1)}, {ImGuiCol_FrameBgHovered, ImVec4(0.16f, 0.19f, 0.27f, 1)}, {ImGuiCol_FrameBgActive, ImVec4(0.22f, 0.26f, 0.36f, 1)},
            {ImGuiCol_NavCursor, ImVec4(1.0f, 0.72f, 0.14f, 1)}, {ImGuiCol_PlotHistogram, ImVec4(1.0f, 0.72f, 0.14f, 1)}, {ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0)},
            {ImGuiCol_TitleBgActive, ImVec4(0.46f, 0.33f, 0.08f, 1)}, {ImGuiCol_ModalWindowDimBg, ImVec4(0, 0, 0, 0.55f)}};
        for (const auto &c : colours)
            ImGui::PushStyleColor(c.first, c.second);
        const auto whole = [&](int size) { return std::floor(static_cast<float>(size) * scale); }; // (gebrochene Ränder geben Listen einen Rollbalken)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(whole(26), whole(18)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(whole(10), whole(7)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(whole(8), whole(5)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, whole(2));
        ImGui::SetNextWindowPos(ImVec2(x, o.y));
        ImGui::SetNextWindowSize(ImVec2(p.width, height));
        ImGui::Begin("##panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        ImDrawList *list = ImGui::GetWindowDrawList();
        list->AddRectFilled(ImVec2(x, o.y), ImVec2(x + std::max(2.0f, 3 * scale), o.y + height), console::accent());

        // Titel: die Seite (mit dem Weg zurück für die Maus) oder was das Menü ist
        bool back = false;
        {
            std::string title = p.inPage ? kPageNames[page] : p.leaving ? (p.again ? "Restart the game?" : "Exit the game?") : "Paused";
            for (char &c : title)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            ImFont *const font = console::head ? console::head : ImGui::GetFont();
            const float size = console::headSize, arrow = p.inPage ? size * 0.7f : 0.0f;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            if (p.inPage)
            {
                ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
                back = ImGui::InvisibleButton("##back", ImVec2(arrow + font->CalcTextSizeA(size, FLT_MAX, 0.0f, title.c_str()).x, size * 1.25f));
                ImGui::PopItemFlag();
                const float cy = at.y + size * 0.55f, half = size * 0.26f;
                list->AddTriangleFilled(ImVec2(at.x + half * 1.3f, cy - half), ImVec2(at.x + half * 1.3f, cy + half), ImVec2(at.x, cy), console::accent(ImGui::IsItemHovered() ? 1.0f : 0.8f));
            }
            else
                ImGui::Dummy(ImVec2(1, size * 1.25f));
            list->AddText(font, size, ImVec2(at.x + arrow, at.y), console::color(255, 255, 255), title.c_str());
            const ImVec2 rule = ImGui::GetCursorScreenPos();
            list->AddRectFilled(rule, ImVec2(rule.x + ImGui::GetContentRegionAvail().x, rule.y + std::max(1.0f, scale)), console::accent(0.45f));
            ImGui::Dummy(ImVec2(1, 8 * scale));
        }

        const float foot = status.empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing() * 1.2f;
        const auto cursorHere = [] { ImGui::SetWindowFocus(), ImGui::SetNavCursorVisible(true), ImGui::SetKeyboardFocusHere(); };
        console::on = true;
        if (!p.inPage)
        {
            // (ist sie höher als das Fenster, wandert sie mit dem Zeiger)
            ImGui::BeginChild("##list", ImVec2(0, -foot), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
            if (p.leaving)
            {
                if (focus)
                    cursorHere();
                if (console::entry("No, go on", false))
                    p.focusNext = 1;
                if (console::entry(p.again ? "Yes, restart" : "Yes, exit", false))
                    (p.again ? restart : quit) = true;
                if (p.again)
                    console::help = "The game starts from the beginning, as after switching the machine on. The race that is running is lost; settings and records stay.";
            }
            else
            {
                if (focus == 1 && p.fresh)
                    cursorHere();
                if (console::entry("Continue", false))
                    resume = true;
                for (int i = Video; i < PageCount; ++i)
                {
                    if (focus == 1 && !p.fresh && page == i)
                        cursorHere();
                    if (console::entry(kPageNames[i], true))
                        page = static_cast<Page>(i), p.focusNext = 2, status.clear();
                }
#ifndef __ANDROID__ // (dort lässt sich ein Programm nicht so einfach ablösen)
                if (console::entry("Restart game", false))
                    p.leaving = p.again = true, p.focusNext = 3;
#endif
                if (console::entry("Exit game", false))
                    p.leaving = true, p.again = false, p.focusNext = 3;
                if (focus == 1)
                    p.fresh = false;
            }
            ImGui::EndChild();
        }
        else
        {
            // (auch die Seite kommt von rechts herein)
            const float t = 1.0f - std::pow(1.0f - p.pageIn, 3.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (0.2f + 0.8f * t));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (1.0f - t) * 48 * scale);
            // (About hat keine Zeilen für den Zeiger; als eigenes Fenster läuft der Text mit hoch und runter)
            ImGui::BeginChild("##page", ImVec2(0, -foot), page == About ? 0 : ImGuiChildFlags_NavFlattened);
            if (focus == 2 && page != About)
                cursorHere();
            else if (focus == 2)
                ImGui::SetWindowFocus();
            drawPage(scale);
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        console::on = false;
        if (!status.empty())
            ImGui::TextDisabled("%s", status.c_str());
        ImGui::End();
        ImGui::PopStyleVar(5);
        ImGui::PopStyleColor(static_cast<int>(std::size(colours)));

        // links neben der Tafel: das Logo, darunter wozu die Zeile unter dem Zeiger da ist
        if (left > W * 0.22f && !settings.wiperPreview)
        {
            if (logo)
            {
                const float w = std::min({left * 0.74f, H * 0.30f * logoAspect, 460 * scale}), h = w / logoAspect;
                const ImVec2 c(o.x + left * 0.5f, o.y + H * 0.22f);
                under->AddImage(static_cast<ImTextureID>(logo), ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.5f), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, static_cast<int>(255 * in)));
            }
            if (!console::help.empty())
            {
                // (eine lange in kleinerer Schrift, damit sie unter dem Logo bleibt)
                const float margin = 22 * scale, width = std::min(left - 2 * margin - 20 * scale, 560 * scale), pad = 16 * scale, room = height * 0.54f - 2 * pad;
                ImFont *const font = ImGui::GetFont();
                float size = ImGui::GetFontSize();
                ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, width - 2 * pad, console::help.c_str());
                for (int i = 0; i < 2 && text.y > room; ++i)
                    size *= 0.86f, text = font->CalcTextSizeA(size, FLT_MAX, width - 2 * pad, console::help.c_str());
                const ImVec2 b(o.x + margin + width, o.y + height - margin), a(o.x + margin, b.y - std::min(text.y, room) - 2 * pad);
                under->AddRectFilled(a, b, IM_COL32(8, 11, 18, 225), 3 * scale);
                under->AddRectFilled(a, ImVec2(a.x + std::max(2.0f, 3 * scale), b.y), console::accent());
                under->PushClipRect(a, ImVec2(b.x, b.y - pad * 0.5f), true);
                under->AddText(font, size, ImVec2(a.x + pad, a.y + pad), IM_COL32(226, 230, 238, 255), console::help.c_str(), nullptr, width - 2 * pad);
                under->PopClipRect();
            }
        }

        {
            const console::Hint move{'^', "Up", "Down", "Move", nullptr}, change{'<', "Left", "Right", "Change", nullptr}, part{'L', "Q", "E", "Tab", nullptr},
                select{'A', "Enter", nullptr, "Select", nullptr}, leave{'B', "Esc", nullptr, p.inPage || p.leaving ? "Back" : "Continue", &back};
            std::vector<console::Hint> hints = {move};
            if (p.inPage && page != About)
                hints.push_back(change);
            if (p.inPage && (page == Video || page == Controls))
                hints.push_back(part);
            if (!(p.inPage && page == About))
                hints.push_back(select);
            hints.push_back(leave);
            console::bar(under, hints.data(), static_cast<int>(hints.size()));
        }
        if (back && !panelBack())
            resume = true;
        busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsAnyItemActive() || controls.cap != ControlsPage::Cap::None;
        if (!console::endFrame(!busy && !(p.inPage && page == About)) && !p.focusNext)
            p.focusNext = p.inPage ? 2 : p.leaving ? 3 : 1;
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
