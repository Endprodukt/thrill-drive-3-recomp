// Alle Einstellungen des Spielers: eine INI-Datei im Projektordner, die der Launcher und das Esc-Menü bearbeiten.
#pragma once

#include "runtime/ps2_host_video.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace td3
{
    enum class Aspect
    {
        Native43,
        Wide169,
        Wide219,
        Screen, // so breit wie das Fenster
        Stretch,
    };
    enum class HudPlacement
    {
        Centre,
        Edges,
        Quarter25,
        Half50,
        Quarter75,
    };

    // Eingabe, wie im MidV Recomp (dort pc/src/config/settings.h)
    struct AxisBinding // "<Gerät> | <Achse>[ inverted][ half]"; leer = Stick und Trigger jedes Pads
    {
        std::string device, axis;
        bool inverted = false, half = false;
        bool bound() const { return !device.empty() && !axis.empty(); }
    };

    struct AnalogKeys // Lenken und Gasgeben mit Tasten nach MAMEs Modell, je 1/60 s
    {
        int sensitivity = 25; // Prozent
        int key_delta = 20, center_delta = 20;
    };

    struct ControlSettings
    {
        std::map<std::string, std::string> key; // Aktion -> Tasten, mit " OR " getrennt
        std::map<std::string, std::string> pad; // Aktion -> "<Gerät> | <n>" oder "<Gerät> | pov <Richtung>"
        AxisBinding steer, accel, brake;
        AnalogKeys steer_keys{25, 22, 37}, accel_keys{25, 200, 200}, brake_keys{25, 200, 200};
        int steer_deadzone = 3, steer_range = 100; // Prozent
        // Pedale und Trigger: nichts bis deadzone, voll ab full; Exponent 1 + (100 - linearity) / 50
        int accel_deadzone = 2, accel_full = 100, accel_linearity = 100;
        int brake_deadzone = 2, brake_full = 100, brake_linearity = 100;
        // Nur für den Stick eines Pads; ein Lenkrad lenkt 1:1
        int stick_mode = 0; // 0 direkt, 1 der Stick dreht das Lenkrad
        int stick_sensitivity = 100, stick_linearity = 100, stick_return = 0;
        bool background_input = false;
        std::string ignore_devices = "vJoy";
        bool sdl_gamepads = true;
    };

    struct FfbSettings
    {
        bool enabled = true;
        std::string device; // leer = das Gerät, das lenkt
        int strength = 100;
        bool invert = false;
        bool rumble = true;
        int rumble_strength = 100;
    };

    struct ActionInfo
    {
        const char *id, *label, *def_key, *def_pad, *group;
    };
    const std::vector<ActionInfo> &action_table();
    void default_bindings(ControlSettings &controls); // Tasten und Knöpfe, nicht die Achsen

    struct Settings
    {
        Settings() { default_bindings(controls); }

        // [video]
        bool highResolution = true; // false: Software-Rasterizer in der Originalauflösung
        PS2WindowMode windowMode = PS2WindowMode::Fullscreen;
        int windowWidth = 1280, windowHeight = 720;
        int monitor = 0;
        std::string monitorDevice; // Gerätename (\\.\DISPLAYn), geht der Position vor
        int internalScale = 4;     // 1..8 x 640x480
        Aspect aspect = Aspect::Screen;
        HudPlacement hud = HudPlacement::Edges;
        int anisotropy = 16;
        bool integerScale = false;
        bool smoothOutput = true;
        bool hideMouse = true;
        bool vsync = true;
        // [audio]
        bool sound = true;
        int volume = 100; // Prozent
        int language = 1; // 0 Japanisch, 1 Englisch: Konamis eigene Texte, Bilder und Stimmen; gilt ab dem nächsten Start
        // [digital], [gamepad], [analog], [keyboard_analog], [controls], [ffb]
        ControlSettings controls;
        FfbSettings ffb;

        enum Preset
        {
            Original,
            Modern,
        };
        void applyPreset(Preset preset);
        bool isPreset(Preset preset) const;

        bool load(const std::string &path);
        bool save(const std::string &path) const;
        void apply(PS2HostVideo &video) const;
    };

    // TD3_INI oder, vom Ordner des Spiels aus (work/elf), die Datei im Projektordner.
    std::string settingsPath();

    // Ein Bild, das als RCDATA in der EXE steckt (launcher.rc, td3_icon.rc); leer, wenn es fehlt.
    std::span<const uint8_t> exeResource(const wchar_t *name);
}
