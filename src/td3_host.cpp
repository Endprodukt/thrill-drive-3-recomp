// Fenster, Renderer und Esc-Menü des Spiels nach den Einstellungen des Spielers.
#include "td3_menu.h"
#include "td3_io.h"

#include "ps2_runtime.h"

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>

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

    class HostUi final : public PS2HostUi
    {
    public:
        HostUi() { ps2HostUi() = this; }

        void Configure(PS2HostVideo &video) override
        {
            m_settings.load(m_menu.iniPath);
            m_settings.apply(video);
            video.hudAreas = {std::begin(kHudAreas), std::end(kHudAreas)};
            m_menu.inGame = true;
            m_menu.page = td3::Menu::Video;
            m_menu.startedHighResolution = m_settings.highResolution;
            video.unthrottled = true;
            video.volume = 0.0f;
        }

        bool Draw(PS2Runtime &runtime, PS2HostVideo &video) override
        {
            updateInput();
            if (m_loading)
            {
                m_loading = !gameShown(runtime);
                if (m_loading)
                    drawLoading();
                else
                {
                    UnloadTexture(m_picture);
                    video.unthrottled = false;
                    m_settings.apply(video);
                }
                return false;
            }
            const bool menuKey = m_controls.action_active("menu"), menuPressed = menuKey && !m_menuHeld;
            m_menuHeld = menuKey;
            const bool back = m_open && m_controls.menu_nav().back, backPressed = back && !m_backHeld;
            m_backHeld = back;
            if ((menuPressed || backPressed) && !m_menu.busy)
            {
                m_open = !m_open;
                m_menu.status.clear();
                if (!m_open && m_menu.dirty)
                    m_menu.save();
            }
            if (!m_open)
                return false;

            const float width = static_cast<float>(GetRenderWidth()), height = static_cast<float>(GetRenderHeight());
            const float scale = std::min(std::max(1.0f, GetWindowScaleDPI().y), std::max(0.75f, height / 640.0f));
            const ImGuiStyle previous = ImGui::GetStyle();
            td3::applyMenuStyle(scale);
            ImGuiIO &io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            loadFont();

            td3::feed_nav(m_menu.controls);
            rlImGuiBegin();
            ImGui::PushFont(m_font, kFontSize * scale);
            ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(width, height), IM_COL32(6, 8, 12, 150));
            const ImVec2 size(std::min(width, 1120.0f * scale), std::min(height, 760.0f * scale));
            ImGui::SetNextWindowPos(ImVec2((width - size.x) * 0.5f, (height - size.y) * 0.5f));
            ImGui::SetNextWindowSize(size);
            ImGui::Begin("##game_menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            m_menu.draw(scale);
            ImGui::End();
            ImGui::PopFont();
            rlImGuiEnd();
            ImGui::GetStyle() = previous;

            m_settings.apply(video);
            if (m_menu.resume || m_menu.quit)
            {
                if (m_menu.dirty)
                    m_menu.save();
                if (m_menu.quit)
                    runtime.requestStop();
                m_menu.resume = m_menu.quit = false;
                m_open = false;
            }
            return m_open;
        }

        void Shutdown() override
        {
            m_controls.ffb_stop();
            m_hub.shutdown();
        }

    private:
        // Das Spiel ist da, sobald sein Vorspann das Konami-Logo zeigt (openProcTitle_ProgLogo). Meldet der Systemtest einen
        // Fehler oder ruft jemand das Testmenü auf, kommt er nie dorthin; dann gibt die Zeit oder die Taste das Bild frei.
        bool gameShown(PS2Runtime &runtime)
        {
            uint32_t state[2]; // Abschnitt des Vorspanns und Schritt darin
            std::memcpy(state, runtime.memory().getRDRAM() + kOpeningState, sizeof(state));
            return (state[0] == kOpeningLogo && state[1] >= kLogoStep) || m_controls.action_active("test") || GetTime() > kLoadingLimit;
        }

        void drawLoading()
        {
            if (!m_picture.id)
            {
                if (const auto data = td3::exeResource(L"LOADING"); !data.empty())
                {
                    const Image image = LoadImageFromMemory(".png", data.data(), static_cast<int>(data.size()));
                    m_picture = LoadTextureFromImage(image);
                    UnloadImage(image);
                    GenTextureMipmaps(&m_picture);
                    SetTextureFilter(m_picture, TEXTURE_FILTER_TRILINEAR);
                }
            }
            const float width = static_cast<float>(GetRenderWidth()), height = static_cast<float>(GetRenderHeight());
            loadFont();
            rlImGuiBegin();
            ImGui::PushFont(m_font, kFontSize);
            td3::drawLoading(m_picture.id, m_picture.id ? static_cast<float>(m_picture.width) / static_cast<float>(m_picture.height) : 1.0f, width, height,
                             "Loading, please wait ...", "Thrill Drive 3 is starting", -1.0f);
            ImGui::PopFont();
            rlImGuiEnd();
        }

        void loadFont()
        {
            if (!m_font && FileExists(kFont))
                m_font = ImGui::GetIO().Fonts->AddFontFromFileTTF(kFont, kFontSize);
        }

        // Geräte lesen, dem Spiel melden, was gedrückt ist, und seine Kraft ans Lenkrad geben
        void updateInput()
        {
            if (!m_inputStarted)
            {
                m_inputStarted = true;
                const HWND window = static_cast<HWND>(GetWindowHandle());
                m_menu.controls.window = window;
                m_hub.init(window, m_settings.controls.ignore_devices, false, m_settings.controls.sdl_gamepads);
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
            td3::CabinetInputs in;
            m_controls.update(in, IsWindowFocused() || m_controls.key_source, GetFrameTime(), m_open);
            const bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT); // Alt+Enter wechselt ins Vollbild
            td3::CabinetState state{in.coin, in.start && !alt, in.service, in.test, in.belt, in.gearUp, in.gearDown, in.steer, in.accel, in.brake};
            if (m_open)
                state = {};
            td3::setCabinetState(state);

            const td3::WheelForce force = td3::wheelForce();
            td3::CabinetForce wheel;
            if (!m_open && force.ageMs < kForceTimeout)
                wheel = {force.torque, force.shake, force.period, force.damping, true};
            if (!m_open)
                m_controls.ffb_update(wheel);
            else if (m_hub.ffb_active())
                m_controls.ffb_update({});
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
        static constexpr const char *kFont = "C:/Windows/Fonts/segoeui.ttf";
        static constexpr float kFontSize = 16.0f;
        td3::Settings m_settings;
        td3::InputHub m_hub;
        td3::Controls m_controls{m_settings, m_hub};
        td3::Menu m_menu{m_settings, td3::settingsPath(), m_hub, m_controls};
        bool m_inputStarted = false, m_menuHeld = false, m_backHeld = false;
        bool m_ffbEnabled = true;
        std::string m_ffbDevice, m_steer; // womit die Kraftausgabe zuletzt gestartet wurde
        ImFont *m_font = nullptr;
        bool m_open = false;

        static constexpr uint32_t kOpeningState = 0x1ee9538, kOpeningLogo = 6, kLogoStep = 20;
        static constexpr double kLoadingLimit = 60.0; // s
        bool m_loading = true;
        Texture2D m_picture{};
    };

    HostUi g_hostUi;
}
