#include "td3_settings.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <sstream>
#include <type_traits>

namespace td3
{
    namespace
    {
        constexpr const char *kLevels[] = {"off", "low", "medium", "high"};
        constexpr const char *kWipers[] = {"off", "slow", "fast"};
        constexpr const char *kWindowModes[] = {"window", "borderless", "fullscreen"};
        constexpr const char *kAspects[] = {"4:3", "16:9", "21:9", "screen", "stretch"};
        constexpr const char *kLanguages[] = {"japanese", "english"};
        constexpr const char *kOutputModes[] = {"off", "windows", "network"};
        constexpr const char *kLinkModes[] = {"off", "host", "join"};
        constexpr const char *kHuds[] = {"centre", "edges", "25", "50", "75"};

        template <typename Enum, size_t N>
        void readEnum(const std::string &text, const char *const (&names)[N], Enum &value)
        {
            for (size_t i = 0; i < N; ++i)
                if (text == names[i])
                    value = static_cast<Enum>(i);
        }

        void readInt(const std::string &text, int low, int high, int &value)
        {
            char *end = nullptr;
            const long v = std::strtol(text.c_str(), &end, 10);
            if (end != text.c_str())
                value = static_cast<int>(std::clamp<long>(v, low, high));
        }

        void readBool(const std::string &text, bool &value) { value = text == "1" || text == "true"; }

        std::string trim(const std::string &text)
        {
            const size_t first = text.find_first_not_of(" \t\r"), last = text.find_last_not_of(" \t\r");
            return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
        }

        AxisBinding parseAxis(const std::string &text)
        {
            AxisBinding b;
            const size_t bar = text.rfind('|');
            if (bar == std::string::npos)
                return b;
            b.device = trim(text.substr(0, bar));
            std::istringstream words(text.substr(bar + 1));
            words >> b.axis;
            for (std::string word; words >> word;)
            {
                b.inverted |= word == "inverted";
                b.half |= word == "half";
            }
            return b;
        }

        std::string formatAxis(const AxisBinding &b)
        {
            return b.bound() ? b.device + " | " + b.axis + (b.inverted ? " inverted" : "") + (b.half ? " half" : "") : "";
        }

        // Alle ganzen Zahlen und Schalter der Eingabe, einmal für Laden und Speichern: field(Abschnitt, Name, Wert, min, max)
        template <typename S, typename Fn>
        void inputFields(S &s, Fn &&field)
        {
            auto &c = s.controls;
            field("analog", "steer_deadzone", c.steer_deadzone, 0, 50);
            field("analog", "steer_range", c.steer_range, 10, 200);
            field("analog", "stick_mode", c.stick_mode, 0, 1);
            field("analog", "stick_sensitivity", c.stick_sensitivity, 10, 300);
            field("analog", "stick_linearity", c.stick_linearity, 0, 100);
            field("analog", "stick_smoothing", c.stick_smoothing, 0, 300);
            field("analog", "stick_return", c.stick_return, 0, 300);
            field("analog", "accel_deadzone", c.accel_deadzone, 0, 90);
            field("analog", "accel_full", c.accel_full, 10, 100);
            field("analog", "accel_linearity", c.accel_linearity, 0, 100);
            field("analog", "brake_deadzone", c.brake_deadzone, 0, 90);
            field("analog", "brake_full", c.brake_full, 10, 100);
            field("analog", "brake_linearity", c.brake_linearity, 0, 100);
            const auto keys = [&](const std::string &name, auto &k) {
                field("keyboard_analog", name + "_sensitivity", k.sensitivity, 1, 400);
                field("keyboard_analog", name + "_key_delta", k.key_delta, 1, 400);
                field("keyboard_analog", name + "_center_delta", k.center_delta, 0, 400);
            };
            keys("steer", c.steer_keys);
            keys("accel", c.accel_keys);
            keys("brake", c.brake_keys);
            field("controls", "background_input", c.background_input, 0, 1);
            field("controls", "sdl_gamepads", c.sdl_gamepads, 0, 1);
            field("controls", "known_pads", c.known_pads, 0, 1);
            field("ffb", "enabled", s.ffb.enabled, 0, 1);
            field("ffb", "strength", s.ffb.strength, 0, 300);
            field("ffb", "invert", s.ffb.invert, 0, 1);
            field("ffb", "rumble", s.ffb.rumble, 0, 1);
            field("ffb", "rumble_strength", s.ffb.rumble_strength, 0, 200);
            field("ffb", "model", s.ffb.model, 0, 1);
            const auto effect = [&](const char *name, auto &value) { field("ffb", std::string("t_") + name, value, 0, 200); };
            effect("master", s.ffb.master); effect("aligning", s.ffb.aligning); effect("cornering", s.ffb.cornering); effect("slip", s.ffb.slip); effect("traction", s.ffb.traction); effect("damping", s.ffb.damping);
            effect("standstill", s.ffb.standstill); effect("engine", s.ffb.engine); effect("rev", s.ffb.rev); effect("shift", s.ffb.shift); effect("collision", s.ffb.collision); effect("contact", s.ffb.contact);
            effect("wall", s.ffb.wall); effect("surface", s.ffb.surface); effect("bump", s.ffb.bump); effect("brake", s.ffb.brake); effect("menu", s.ffb.menu); effect("notches", s.ffb.notches);
        }

        template <typename Fn>
        void presetFields(Settings &s, Settings::Preset preset, Fn &&field)
        {
            const bool native = preset == Settings::Native, upgraded = preset >= Settings::UpgradedLow;
            const int step = upgraded ? preset - Settings::UpgradedLow : 2; // 0 Low, 1 Medium, 2 High
            const int some = !upgraded ? 0 : step ? 2 : 1;                  // Wetter und Trümmer: aus, wenig, mittel
            field(s.internalScale, native ? 1 : step == 0 ? 2 : step == 1 ? 3 : 4);
            field(s.aspect, native ? Aspect::Native43 : Aspect::Screen);
            field(s.hud, native ? HudPlacement::Centre : HudPlacement::Edges);
            field(s.anisotropy, native ? 1 : step == 0 ? 4 : 16);
            // (Licht, Schatten und Spiegelungen kosten am meisten: erst ab Medium)
            field(s.light, upgraded && step ? 100 : 0);
            field(s.shadows, upgraded && step ? 100 : 0);
            field(s.reflections, upgraded && step ? 100 : 0);
            field(s.glow, upgraded ? 100 : 0);
            field(s.colour, upgraded ? 50 : 0);
            field(s.smoothEdges, !native);
            field(s.speedBlur, some);
            field(s.shadowQuality, step == 2 ? 2 : 1);
            field(s.reflectionQuality, step == 2 ? 2 : 1);
            field(s.rain, some);
            field(s.windscreen, some);
            field(s.wiper, upgraded ? 2 : 0);
            field(s.fog, some);
            field(s.sun, some);
            field(s.sunGlare, upgraded ? 25 : 100);
            field(s.debris, some);
        }
    }

    // Die Belegung wie im MidV Recomp, soweit das Spiel sie hat: RT Gas, LT Bremse, RB / LB schalten, Back Münze. Auf der
    // Tastatur zusätzlich die Vorgaben von MAME (Start 1, Service 9, Gas Strg links, Bremse Alt links). Esc beendet das
    // Spiel (abschaltbar: Quit game auf None), P hält es an und öffnet das Menü.
    const std::vector<ActionInfo> &action_table()
    {
        static const std::vector<ActionInfo> table = {
            {"coin", "Insert coin", "5", "XInput | 7", "Operator"},
            {"start", "Start / view", "ENTER OR 1", "XInput | 8", "Operator"},
            {"service", "Service", "F3 OR 9", "", "Operator"},
            {"test", "Test menu", "F2", "", "Operator"},
            {"menu", "Pause / options menu", "P", "XInput | 11", "Menu"},
            {"quit", "Quit game", "ESC", "", "Menu"},
            {"menu_accept", "Menu: accept", "NONE", "XInput | 1", "Menu"},
            {"menu_back", "Menu: back", "NONE", "XInput | 2", "Menu"},
            {"steer_left", "Steer left", "LEFT", "", "Driving"},
            {"steer_right", "Steer right", "RIGHT", "", "Driving"},
            {"accel", "Accelerator", "UP OR LCONTROL", "", "Driving"},
            {"brake", "Brake", "DOWN OR LALT", "", "Driving"},
            {"shift_up", "Shift up", "E", "XInput | 6", "Driving"},
            {"shift_down", "Shift down", "Q", "XInput | 5", "Driving"},
            {"belt", "Seat belt on / off", "B", "XInput | 4", "Driving"},
        };
        return table;
    }

    void default_bindings(ControlSettings &controls)
    {
        for (const ActionInfo &action : action_table())
        {
            controls.key[action.id] = action.def_key;
            controls.pad[action.id] = action.def_pad;
        }
    }

    namespace
    {
        struct DetailLevel
        {
            int internalScale, anisotropy;
            bool light, reflections;
            int shadowQuality, reflectionQuality;
        };
        constexpr DetailLevel kDetails[Settings::DetailCount] = {
            {2, 4, false, false, 1, 1}, {3, 16, true, true, 1, 1}, {4, 16, true, true, 2, 2}, {6, 16, true, true, 3, 3}};
    }

    void Settings::applyDetail(Detail detail)
    {
        const DetailLevel &level = kDetails[detail];
        const auto set = [](int &strength, bool on) { strength = !on ? 0 : strength ? strength : 100; };
        internalScale = level.internalScale;
        anisotropy = level.anisotropy;
        set(light, level.light);
        set(shadows, level.light);
        set(reflections, level.reflections);
        shadowQuality = level.shadowQuality;
        reflectionQuality = level.reflectionQuality;
        smoothEdges = true;
    }

    Settings::Detail Settings::detail() const
    {
        for (int i = 0; i < DetailCount; ++i)
        {
            const DetailLevel &level = kDetails[i];
            if (internalScale == level.internalScale && anisotropy == level.anisotropy && (light > 0) == level.light &&
                (shadows > 0) == level.light && (reflections > 0) == level.reflections && shadowQuality == level.shadowQuality &&
                reflectionQuality == level.reflectionQuality && smoothEdges)
                return static_cast<Detail>(i);
        }
        return Custom;
    }

    void Settings::applyPreset(Preset preset)
    {
        presetFields(*this, preset, [](auto &f, auto value) { f = value; });
    }

    bool Settings::isPreset(Preset preset) const
    {
        Settings copy = *this;
        bool same = true;
        presetFields(copy, preset, [&](auto &f, auto value) { same = same && f == value; });
        return same;
    }

    bool Settings::load(const std::string &path)
    {
        std::ifstream in(path);
        if (!in)
            return false;
        autoDetail = false;
        using Text = const std::string &;
        std::map<std::string, std::function<void(Text)>> fields = {
            {"video.renderer", [&](Text v) { highResolution = v != "software"; vulkan = v == "vulkan"; }},
            {"video.window_mode", [&](Text v) { readEnum(v, kWindowModes, windowMode); }},
            {"video.window_width", [&](Text v) { readInt(v, 320, 16384, windowWidth); }},
            {"video.window_height", [&](Text v) { readInt(v, 240, 16384, windowHeight); }},
            {"video.monitor", [&](Text v) { readInt(v, 0, 63, monitor); }},
            {"video.monitor_device", [&](Text v) { monitorDevice = v; }},
            {"video.internal_scale", [&](Text v) { readInt(v, 1, 8, internalScale); }},
            {"video.aspect", [&](Text v) { readEnum(v, kAspects, aspect); }},
            {"video.hud", [&](Text v) { readEnum(v, kHuds, hud); }},
            {"video.anisotropy", [&](Text v) { readInt(v, 1, 16, anisotropy); }},
            {"video.light", [&](Text v) { readInt(v, 0, 200, light); }},
            {"video.glow", [&](Text v) { readInt(v, 0, 200, glow); }},
            {"video.shadows", [&](Text v) { readInt(v, 0, 200, shadows); }},
            {"video.reflections", [&](Text v) { readInt(v, 0, 200, reflections); }},
            {"video.colour", [&](Text v) { readInt(v, 0, 200, colour); }},
            {"video.smooth_edges", [&](Text v) { readBool(v, smoothEdges); }},
            {"video.speed_blur", [&](Text v) { readEnum(v, kLevels, speedBlur); }},
            {"video.shadow_quality", [&](Text v) { readEnum(v, kLevels, shadowQuality); shadowQuality = std::max(shadowQuality, 1); }},
            {"video.reflection_quality", [&](Text v) { readEnum(v, kLevels, reflectionQuality); reflectionQuality = std::max(reflectionQuality, 1); }},
            {"video.rain", [&](Text v) { readEnum(v, kLevels, rain); }},
            {"video.fog", [&](Text v) { readEnum(v, kLevels, fog); }},
            {"video.sun", [&](Text v) { readEnum(v, kLevels, sun); }},
            {"video.sun_glare", [&](Text v) { readInt(v, 0, 100, sunGlare); }},
            {"video.sparks", [&](Text v) { readEnum(v, kLevels, debris); }},
            {"video.windscreen_drops", [&](Text v) { readEnum(v, kLevels, windscreen); }},
            {"video.wiper", [&](Text v) { readEnum(v, kWipers, wiper); }},
            {"video.wiper1_x", [&](Text v) { readInt(v, -700, 700, wiperX[0]); }},
            {"video.wiper1_y", [&](Text v) { readInt(v, 200, 520, wiperY[0]); }},
            {"video.wiper1_length", [&](Text v) { readInt(v, 100, 900, wiperLength[0]); }},
            {"video.wiper2_x", [&](Text v) { readInt(v, -700, 700, wiperX[1]); }},
            {"video.wiper2_y", [&](Text v) { readInt(v, 200, 520, wiperY[1]); }},
            {"video.wiper2_length", [&](Text v) { readInt(v, 100, 900, wiperLength[1]); }},
            {"video.wiper_rest", [&](Text v) { readInt(v, -30, 210, wiperRest); }},
            {"video.wiper_end", [&](Text v) { readInt(v, -30, 210, wiperEnd); }},
            {"video.wiper_width", [&](Text v) { readInt(v, 2, 80, wiperWidth); }},
            {"video.auto_detail", [&](Text v) { readBool(v, autoDetail); }},
            {"video.measured_card", [&](Text v) { measuredCard = v; }},
            {"video.integer_scale", [&](Text v) { readBool(v, integerScale); }},
            {"video.smooth_output", [&](Text v) { readBool(v, smoothOutput); }},
            {"video.hide_mouse", [&](Text v) { readBool(v, hideMouse); }},
            {"video.texture_packs", [&](Text v) { readBool(v, texturePacks); }},
            {"video.export_textures", [&](Text v) { readBool(v, exportTextures); }},
            {"video.vsync", [&](Text v) { readBool(v, vsync); }},
            {"audio.enabled", [&](Text v) { readBool(v, sound); }},
            {"audio.menu_sounds", [&](Text v) { readBool(v, menuSounds); }},
            {"game.language", [&](Text v) { readEnum(v, kLanguages, language); }},
            {"game.difficulty", [&](Text v) { readInt(v, 0, 7, difficulty); }},
            {"game.free_play", [&](Text v) { readBool(v, freePlay); }},
            {"game.seat_belt_always_fastened", [&](Text v) { readBool(v, beltAlways); }},
            {"game.early_traffic", [&](Text v) { readBool(v, earlyTraffic); }},
            {"game.seat_belt_power", [&](Text v) { readInt(v, 0, 2, beltPower); }},
            {"game.speed_unit", [&](Text v) { readInt(v, 0, 1, speedUnit); }},
            {"game.attract_sound", [&](Text v) { readInt(v, 0, 2, attractSound); }},
            {"game.bgm_in_game", [&](Text v) { readBool(v, bgmInGame); }},
            {"game.scream", [&](Text v) { readBool(v, scream); }},
            {"game.police_siren", [&](Text v) { readBool(v, siren); }},
            {"game.bgm_volume", [&](Text v) { readInt(v, 0, 30, bgmVolume); }},
            {"game.effects_volume", [&](Text v) { readInt(v, 0, 30, effectsVolume); }},
            {"outputs.mode", [&](Text v) { readEnum(v, kOutputModes, outputMode); }},
            {"outputs.port", [&](Text v) { readInt(v, 1, 65535, outputPort); }},
            {"outputs.game_name", [&](Text v) { if (!v.empty()) outputGame = v; }},
            {"link.mode", [&](Text v) { readEnum(v, kLinkModes, linkMode); }},
            {"link.address", [&](Text v) { linkAddress = v; }},
            {"link.port", [&](Text v) { readInt(v, 1, 65535, linkPort); }},
            {"link.name", [&](Text v) { if (!v.empty()) playerName = v; }},
            {"link.notices", [&](Text v) { readBool(v, linkNotices); }},
            {"link.notices_lan", [&](Text v) { readBool(v, linkNoticesLan); }},
            {"link.show_ping", [&](Text v) { readBool(v, linkShowPing); }},
            {"link.smooth", [&](Text v) { readBool(v, linkSmooth); }},
            {"link.upnp", [&](Text v) { readBool(v, upnp); }},
            {"link.lobby", [&](Text v) { lobby = v; }},
            {"link.rooms_show", [&](Text v) { readBool(v, roomsShow); }},
            {"link.rooms_notice", [&](Text v) { readBool(v, roomsNotice); }},
            {"link.rooms_server", [&](Text v) { if (!v.empty()) roomsServer = v; }},
            {"audio.volume", [&](Text v) { readInt(v, 0, 100, volume); }},
            {"analog.steer_axis", [&](Text v) { controls.steer = parseAxis(v); }},
            {"analog.accel_axis", [&](Text v) { controls.accel = parseAxis(v); }},
            {"analog.brake_axis", [&](Text v) { controls.brake = parseAxis(v); }},
            {"controls.ignore_devices", [&](Text v) { controls.ignore_devices = v; }},
            {"ffb.device", [&](Text v) { ffb.device = v; }},
        };
        for (const ActionInfo &action : action_table())
        {
            fields[std::string("digital.") + action.id] = [this, id = action.id](Text v) { controls.key[id] = v; };
            fields[std::string("gamepad.") + action.id] = [this, id = action.id](Text v) { controls.pad[id] = v; };
        }
        inputFields(*this, [&](const std::string &section, const std::string &name, auto &value, int low, int high) {
            fields[section + "." + name] = [&value, low, high](Text v) {
                int number = static_cast<int>(value);
                readInt(v, low, high, number);
                value = static_cast<std::remove_reference_t<decltype(value)>>(number);
            };
        });
        // (eine Datei von vor der Aktion Quit game hat Esc für das Menü: dann bekommt das Menü P und Esc beendet)
        const std::string quitKey = controls.key["quit"];
        controls.key["quit"].clear();
        bool quitRead = false;
        fields["digital.quit"] = [&](Text v) { controls.key["quit"] = v; quitRead = true; };
        // (eine Datei von vor der Vorgabe "Gamepad" mit unverändertem Stick bekommt deren Kurve)
        bool smoothingRead = false, linearityRead = false;
        std::string section, line;
        while (std::getline(in, line))
        {
            line = trim(line);
            if (line.empty() || line[0] == ';' || line[0] == '#')
                continue;
            if (line.front() == '[' && line.back() == ']')
            {
                section = line.substr(1, line.size() - 2);
                continue;
            }
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            const std::string name = section + "." + trim(line.substr(0, equals));
            smoothingRead |= name == "analog.stick_smoothing";
            linearityRead |= name == "analog.stick_linearity";
            const auto field = fields.find(name);
            if (field != fields.end())
                field->second(trim(line.substr(equals + 1)));
        }
        if (linearityRead && !smoothingRead && controls.stick_linearity == 100 && controls.stick_sensitivity == 100)
            controls.stick_linearity = ControlSettings::kStickLinearity;
        if (!quitRead)
        {
            controls.key["quit"] = quitKey;
            if (controls.key["menu"] == "ESC" || controls.key["menu"] == "esc" || controls.key["menu"] == "Esc")
                controls.key["menu"] = "P";
        }
        return true;
    }

    bool Settings::save(const std::string &path) const
    {
        std::ofstream out(path, std::ios::trunc);
        out << "; Thrill Drive 3 Recomp settings, written by the launcher and the game's menu\n"
            << "[video]\n"
            << "renderer = " << (!highResolution ? "software" : vulkan ? "vulkan" : "opengl") << "\n"
            << "window_mode = " << kWindowModes[static_cast<int>(windowMode)] << "\n"
            << "window_width = " << windowWidth << "\n"
            << "window_height = " << windowHeight << "\n"
            << "monitor = " << monitor << "\n"
            << "monitor_device = " << monitorDevice << "\n"
            << "internal_scale = " << internalScale << "\n"
            << "aspect = " << kAspects[static_cast<int>(aspect)] << "\n"
            << "hud = " << kHuds[static_cast<int>(hud)] << "\n"
            << "anisotropy = " << anisotropy << "\n"
            << "light = " << light << "\n"
            << "glow = " << glow << "\n"
            << "shadows = " << shadows << "\n"
            << "reflections = " << reflections << "\n"
            << "colour = " << colour << "\n"
            << "smooth_edges = " << smoothEdges << "\n"
            << "speed_blur = " << kLevels[speedBlur] << "\n"
            << "shadow_quality = " << kLevels[shadowQuality] << "\n"
            << "reflection_quality = " << kLevels[reflectionQuality] << "\n"
            << "rain = " << kLevels[rain] << "\n"
            << "fog = " << kLevels[fog] << "\n"
            << "sun = " << kLevels[sun] << "\n"
            << "sun_glare = " << sunGlare << "\n"
            << "sparks = " << kLevels[debris] << "\n"
            << "windscreen_drops = " << kLevels[windscreen] << "\n"
            << "wiper = " << kWipers[wiper] << "\n"
            << "wiper1_x = " << wiperX[0] << "\n"
            << "wiper1_y = " << wiperY[0] << "\n"
            << "wiper1_length = " << wiperLength[0] << "\n"
            << "wiper2_x = " << wiperX[1] << "\n"
            << "wiper2_y = " << wiperY[1] << "\n"
            << "wiper2_length = " << wiperLength[1] << "\n"
            << "wiper_rest = " << wiperRest << "\n"
            << "wiper_end = " << wiperEnd << "\n"
            << "wiper_width = " << wiperWidth << "\n"
            << "auto_detail = " << autoDetail << "\n"
            << "measured_card = " << measuredCard << "\n"
            << "integer_scale = " << integerScale << "\n"
            << "smooth_output = " << smoothOutput << "\n"
            << "hide_mouse = " << hideMouse << "\n"
            << "texture_packs = " << texturePacks << "\n"
            << "export_textures = " << exportTextures << "\n"
            << "vsync = " << vsync << "\n"
            << "\n[audio]\n"
            << "enabled = " << sound << "\n"
            << "volume = " << volume << "\n"
            << "menu_sounds = " << menuSounds << "\n"
            << "\n[game]\n"
            << "language = " << kLanguages[language] << "\n"
            << "seat_belt_always_fastened = " << beltAlways << "\n"
            << "early_traffic = " << earlyTraffic << "\n"
            << "; the test menu's options, written into the game's config.xml at every start\n"
            << "difficulty = " << difficulty << "\n"
            << "free_play = " << freePlay << "\n"
            << "seat_belt_power = " << beltPower << "\n"
            << "speed_unit = " << speedUnit << "\n"
            << "attract_sound = " << attractSound << "\n"
            << "bgm_in_game = " << bgmInGame << "\n"
            << "scream = " << scream << "\n"
            << "police_siren = " << siren << "\n"
            << "bgm_volume = " << bgmVolume << "\n"
            << "effects_volume = " << effectsVolume << "\n"
            << "\n[outputs]\n"
            << "; mode: off | windows (MAMEOutput window, MameHooker) | network (TCP, Hook Of The Reaper)\n"
            << "mode = " << kOutputModes[outputMode] << "\n"
            << "port = " << outputPort << "\n"
            << "game_name = " << outputGame << "\n"
            << "\n[link]\n"
            << "; linked play in the local network over UDP: off | host (waits on port) | join (address of the host, auto: looked for)\n"
            << "; the cabinet's NETWORK ID is the test menu's (network.xml). Rooms for players elsewhere: launcher, Network / Link\n"
            << "mode = " << kLinkModes[linkMode] << "\n"
            << "address = " << linkAddress << "\n"
            << "port = " << linkPort << "\n"
            << "name = " << playerName << "\n"
            << "; notices over the game's picture about the connection: online play, the local network; the ping all the time\n"
            << "notices = " << linkNotices << "\n"
            << "notices_lan = " << linkNoticesLan << "\n"
            << "show_ping = " << linkShowPing << "\n"
            << "; packets that arrive unevenly are passed to the game evenly (the other cars move smoother on a weak line)\n"
            << "smooth = " << linkSmooth << "\n"
            << "upnp = " << upnp << "\n"
            << "lobby = " << lobby << "\n"
            << "; public rooms: rooms_show: the list of rooms that are open anywhere, in the launcher; rooms_notice: a line over the\n"
            << "; game's picture when one opens; rooms_server: the ntfy server that carries the list (everybody uses the same)\n"
            << "rooms_show = " << roomsShow << "\n"
            << "rooms_notice = " << roomsNotice << "\n"
            << "rooms_server = " << roomsServer << "\n"
            << "\n; action = key, several with OR between them\n[digital]\n";
        const auto binding = [&](const std::map<std::string, std::string> &list, const char *id) {
            const auto found = list.find(id);
            out << id << " = " << (found == list.end() ? "" : found->second) << "\n";
        };
        for (const ActionInfo &action : action_table())
            binding(controls.key, action.id);
        out << "\n; action = <device> | <button>, <device> | pov <direction>, <device> | lt / rt\n[gamepad]\n";
        for (const ActionInfo &action : action_table())
            binding(controls.pad, action.id);
        out << "\n; <device> | <axis>[ inverted][ half]; empty: every gamepad's left stick and triggers\n[analog]\n"
            << "steer_axis = " << formatAxis(controls.steer) << "\n"
            << "accel_axis = " << formatAxis(controls.accel) << "\n"
            << "brake_axis = " << formatAxis(controls.brake) << "\n";
        std::string current = "analog";
        inputFields(*this, [&](const std::string &section, const std::string &name, const auto &value, int, int) {
            if (section != current)
            {
                out << "\n[" << section << "]\n";
                if (section == "controls")
                    out << "ignore_devices = " << controls.ignore_devices << "\n";
                if (section == "ffb")
                    out << "device = " << ffb.device << "\n";
                current = section;
            }
            out << name << " = " << static_cast<int>(value) << "\n";
        });
        out.close();
        return !out.fail();
    }

    void Settings::apply(PS2HostVideo &video) const
    {
        video.title = "Thrill Drive 3";
        video.highResolution = highResolution;
        video.vulkan = vulkan;
        video.windowMode = windowMode;
        // RecompLauncher im Big-Picture-Modus (Sofa, Steam Deck): dort erwartet man das volle Bild; die Einstellung bleibt, wie sie ist
        if (const char *mode = std::getenv("RECOMPLAUNCHER_MODE"); mode && std::strcmp(mode, "bigpicture") == 0 && windowMode == PS2WindowMode::Window)
            video.windowMode = PS2WindowMode::Fullscreen;
        video.windowWidth = windowWidth;
        video.windowHeight = windowHeight;
        video.monitor = monitor;
        video.monitorDevice = monitorDevice;
        video.vsync = vsync;
        video.hideMouse = hideMouse;
        video.volume = sound ? static_cast<float>(volume) / 100.0f : 0.0f;

        static constexpr float kShapes[] = {4.0f / 3.0f, 16.0f / 9.0f, 21.0f / 9.0f, 0.0f, 4.0f / 3.0f};
        static constexpr float kSpeedBlur[] = {0.0f, 0.5f, 1.0f, 1.8f}, kRain[] = {0.0f, 0.5f, 1.0f, 1.6f};
        static constexpr float kWiper[] = {0.0f, 2.4f, 1.2f}; // Sekunden von einem Wischen zum nächsten
        static constexpr uint32_t kHudPercent[] = {0, 100, 25, 50, 75};
        video.hd.scale = static_cast<uint32_t>(internalScale);
        video.hd.aspect = kShapes[static_cast<int>(aspect)];
        video.hd.stretch = aspect == Aspect::Stretch;
        video.hd.hudEdgePercent = kHudPercent[static_cast<int>(hud)];
        video.hd.anisotropy = static_cast<uint32_t>(anisotropy);
        const auto part = [](int percent) { return static_cast<float>(percent) / 100.0f; };
        video.hd.effects = {part(light), part(glow), part(shadows), part(reflections), part(colour), smoothEdges, kSpeedBlur[speedBlur],
                            static_cast<uint32_t>(shadowQuality - 1), static_cast<uint32_t>(reflectionQuality - 1), kRain[rain], kRain[windscreen], kWiper[wiper]};
        for (int i = 0; i < 2; ++i)
            video.hd.effects.wipers[i] = {static_cast<float>(wiperX[i]), static_cast<float>(wiperY[i]), static_cast<float>(wiperLength[i])};
        video.hd.effects.wiperRest = static_cast<float>(wiperRest) * 3.14159265f / 180.0f;
        video.hd.effects.wiperEnd = static_cast<float>(wiperEnd == wiperRest ? wiperRest + 1 : wiperEnd) * 3.14159265f / 180.0f;
        video.hd.effects.wiperWidth = static_cast<float>(wiperWidth);
        video.hd.effects.wiperPreview = wiperPreview;
        video.hd.effects.fog = kRain[fog];
        video.hd.effects.sun = kRain[sun];
        video.hd.effects.debris = kRain[debris];
        video.hd.integerScale = integerScale;
        video.hd.smooth = smoothOutput;
    }

    std::atomic<bool> g_gameConfigChanged{false};

    std::string gameConfigPath()
    {
        const char *dir = std::getenv("TD3_SAVE_DIR");
        return std::string(dir && *dir ? dir : "../save") + "/nvram/config.xml";
    }

    bool Settings::readGameConfig(const std::string &configXml)
    {
        std::ifstream in(configXml, std::ios::binary);
        const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        // Ein Eintrag: Typ 3, Länge des Namens mit abschließender 0, Name, 0, das Byte mit dem Wert
        const auto value = [&](const char *name, int low, int high) -> int {
            std::string key{char(3), static_cast<char>(std::strlen(name) + 1)};
            key += name;
            key += '\0';
            const size_t at = data.find(key);
            if (at == std::string::npos || at + key.size() >= data.size())
                return -1;
            const int v = static_cast<uint8_t>(data[at + key.size()]);
            return v >= low && v <= high ? v : -1;
        };
        bool changed = false;
        const auto take = [&](const char *name, int low, int high, auto &field) {
            const int v = value(name, low, high);
            if (v < 0 || static_cast<int>(field) == v)
                return;
            field = static_cast<std::remove_reference_t<decltype(field)>>(v);
            changed = true;
        };
        take("language", 0, 1, language);
        take("difficulty0", 0, 7, difficulty);
        take("free", 0, 1, freePlay);
        take("seat_belt_power", 0, 2, beltPower);
        take("speed_meter", 0, 1, speedUnit);
        take("attract", 0, 2, attractSound);
        take("bgm_in_gm", 0, 1, bgmInGame);
        take("scream_in_am", 0, 1, scream);
        take("police_siren", 0, 1, siren);
        take("bgm_vol", 0, 30, bgmVolume);
        take("se_vol", 0, 30, effectsVolume);
        return changed;
    }

    bool Settings::patchGameConfig(std::vector<uint8_t> &data) const
    {
        // Ein Eintrag: Typ 3, Länge des Namens mit abschließender 0, Name, 0, das Byte mit dem Wert
        const auto value = [&](const char *name) -> uint8_t * {
            std::vector<uint8_t> key{3, static_cast<uint8_t>(std::strlen(name) + 1)};
            key.insert(key.end(), name, name + std::strlen(name) + 1);
            const auto found = std::search(data.begin(), data.end(), key.begin(), key.end());
            return data.end() - found > static_cast<ptrdiff_t>(key.size()) ? &*(found + static_cast<ptrdiff_t>(key.size())) : nullptr;
        };
        if (!value("language"))
            return false;
        const std::pair<const char *, int> options[] = {
            {"language", language}, {"difficulty0", difficulty}, {"difficulty1", difficulty}, {"difficulty2", difficulty},
            {"free", freePlay}, {"seat_belt_power", beltPower}, {"speed_meter", speedUnit}, {"attract", attractSound},
            {"bgm_in_gm", bgmInGame}, {"scream_in_am", scream}, {"police_siren", siren}, {"bgm_vol", bgmVolume},
            {"se_vol", effectsVolume},
        };
        for (const auto &[name, setting] : options)
            if (uint8_t *at = value(name))
                *at = static_cast<uint8_t>(setting);
        return true;
    }

    bool Settings::writeGameConfig(const std::string &configXml) const
    {
        std::vector<uint8_t> data;
        {
            std::ifstream in(configXml, std::ios::binary);
            if (!in)
                return false;
            data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        if (!patchGameConfig(data))
            return false;
        std::ofstream out(configXml, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
        return static_cast<bool>(out);
    }

    std::string settingsPath()
    {
        const char *path = std::getenv("TD3_INI");
        return path && *path ? path : "../../thrilldrive3.ini";
    }

#ifdef _WIN32 // (Linux: linux/resources.cpp)
    std::span<const uint8_t> exeResource(const wchar_t *name)
    {
        const HRSRC found = FindResourceW(nullptr, name, MAKEINTRESOURCEW(10)); // RT_RCDATA
        const HGLOBAL data = found ? LoadResource(nullptr, found) : nullptr;
        if (!data)
            return {};
        return {static_cast<const uint8_t *>(LockResource(data)), SizeofResource(nullptr, found)};
    }
#endif
}
