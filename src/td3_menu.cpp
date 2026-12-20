// Aufbau, Farben und Bedienelemente wie im MidV Recomp Launcher.
#include "td3_menu.h"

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
            ImGui::SeparatorText("In the game");
            ImGui::TextUnformatted("Esc opens these pages over the picture and pauses the game.");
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
        if (ok)
            dirty = false;
        status = ok ? "Saved." : "Saving failed.";
        return ok;
    }

    void Menu::draw(float scale, uint64_t logo, float logoAspect)
    {
        static const char *const names[PageCount] = {"Home", "Video", "Audio", "Controls", "About"};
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
