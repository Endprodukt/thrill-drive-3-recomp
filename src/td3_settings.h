// Alle Einstellungen des Spielers: eine INI-Datei im Projektordner, die der Launcher und das Esc-Menü bearbeiten.
#pragma once

#include "runtime/ps2_host_video.h"

#include <atomic>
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
        // Vorgabe "Gamepad" (wie im MidV Recomp): um die Mitte feiner, und das Lenkrad folgt dem Stick in stick_smoothing ms
        // von der Mitte zum Anschlag, zurück doppelt so schnell. Linear wie früher: 100 und 0. Ein Lenkrad bleibt 1:1.
        static constexpr int kStickLinearity = 60, kStickSmoothing = 70;
        int stick_sensitivity = 100, stick_linearity = kStickLinearity, stick_smoothing = kStickSmoothing, stick_return = 0;
        bool background_input = false;
        std::string ignore_devices = "vJoy";
        bool sdl_gamepads = true;
        // Ein Pad, das Windows als einfachen Joystick liest und SDLs Liste kennt (auch gamecontrollerdb.txt neben dem Programm),
        // wird wie ein Xbox-Pad belegt
        bool known_pads = true;
    };

    struct FfbSettings
    {
        bool enabled = true;
        std::string device; // leer = das Gerät, das lenkt
        int strength = 100;
        bool invert = false;
        bool rumble = true;
        int rumble_strength = 100;
        // 0 die Kraft des Automaten, 1 aus der Telemetrie des Autos (td3_ffb_telemetry); die Effekte in Prozent, 100 vorgesehen
        int model = 0;
        int master = 100, aligning = 100, cornering = 100, slip = 100, traction = 100, damping = 100, standstill = 100;
        int engine = 100, rev = 100, shift = 100, collision = 100, contact = 100, wall = 100, surface = 100, bump = 100, brake = 100;
        int menu = 100, notches = 100;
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
#ifdef _WIN32
        bool vulkan = false;        // hochauflösend mit Vulkan statt OpenGL
#else
        bool vulkan = true;
#endif
        PS2WindowMode windowMode = PS2WindowMode::Fullscreen;
        int windowWidth = 1280, windowHeight = 720;
        int monitor = 0;
        std::string monitorDevice; // Gerätename (\\.\DISPLAYn), geht der Position vor
        int internalScale = 4;     // 1..8 x 640x480
        Aspect aspect = Aspect::Screen;
        HudPlacement hud = HudPlacement::Edges;
        int anisotropy = 16;
        // Licht- und Bildeffekte des Vulkan-Renderers in Prozent, 0 = aus (GSHdSettings::Effects)
        int light = 100, glow = 100, shadows = 100, reflections = 100, colour = 50;
        bool smoothEdges = true;
        int speedBlur = 2; // Schlieren zu den Rändern nach Tempo: 0 aus, 1 wenig, 2 mittel, 3 viel
        int shadowQuality = 2, reflectionQuality = 2; // 1 niedrig, 2 mittel, 3 hoch
        int rain = 2;      // fallende Tropfen im Regen: 0 aus, 1 wenig, 2 mittel, 3 viel
        int fog = 2;        // Bodennebel, wo das Spiel Nebel hat: ebenso
        int sun = 2;        // Blendung des hellen Himmels, Strahlen und warmes Licht der tiefen Sonne: ebenso
        int sunGlare = 25;  // Linsenblende des Spiels selbst in Prozent, 100 wie am Automaten; mit jedem Renderer
        int debris = 2;     // Funken, Splitter und Rauch beim Aufprall und beim Schleifen: ebenso
        int windscreen = 2; // Tropfen auf der Windschutzscheibe im Regen, aus dem Auto gesehen: ebenso
        int wiper = 2;      // Scheibenwischer dazu: 0 aus, 1 langsam, 2 schnell
        // Die beiden Wischer (0 der linke, von dem man nur das Ende sieht; 1 der des Fahrers, mit dem Drehpunkt rechts neben dem Lenkrad): Drehpunkt in Originalpixeln (x ab der Bildmitte, y ab oben) und Länge;
        // Ruhelage und Umkehrpunkt in Grad gegen den Uhrzeigersinn ab "zeigt nach rechts"; Breite des Gummis.
        // Vorgabe nach einem Rechtslenker (Fotos des Nutzers): beide liegen in Ruhe flach nach links und schwenken weit
        // nach rechts, bis der des Fahrers dicht neben seiner Säule und gleichlaufend mit ihr steht. In Ruhe reicht er bis zum Drehpunkt des anderen. Die Werte gelten für
        // die Pkw mit Lenkrad rechts in 21:9; für andere Cockpits und Bildformate rechnet der Renderer sie um (PlaceWipers).
        int wiperX[2] = {-130, 370}, wiperY[2] = {390, 390}, wiperLength[2] = {420, 500};
        int wiperRest = 181, wiperEnd = 67, wiperWidth = 16;
        bool wiperPreview = false; // nur im Menü: beide Endlagen zugleich zeigen (wird nicht gespeichert)
        // Der Detailgrad passt sich dem Rechner an: das Spiel misst einmal in einem Rennen (td3_host.cpp, measureDetail) und
        // merkt sich, für welche Grafikkarte. Eine vorhandene Datei ohne den Eintrag behält ihre Werte.
        bool autoDetail = true;
        std::string measuredCard;
        bool integerScale = false;
        bool smoothOutput = true;
        bool hideMouse = true;
        bool texturePacks = true;    // Bilder aus textures/replace statt der Texturen des Spiels (td3_textures.h)
        bool exportTextures = false; // jede gezeichnete Textur nach textures/dump
        bool vsync = true;
        // [audio]
        bool sound = true;
        bool menuSounds = true; // Töne im Menü des Spiels
        int volume = 100; // Prozent
        int language = 1; // 0 Japanisch, 1 Englisch: Konamis eigene Texte, Bilder und Stimmen; gilt ab dem nächsten Start
        // Einstellungen aus dem Testmenü (config.xml), bei jedem Start eingetragen wie die Sprache
        int difficulty = 3;       // 0..7: 1:EASIEST .. 8:HARDEST, für alle drei Regionen
        bool freePlay = false;
        bool beltAlways = true;   // Gurt immer angelegt; ohne ihn zieht das Spiel bei Unfällen mehr Kondition ab und verwarnt
        bool earlyTraffic = true; // Autos weiter weg erscheinen lassen (td3_traffic.h)
        int beltPower = 0;        // 0 aus, 1 schwach, 2 stark (das Spiel: HARD)
        int speedUnit = 0;        // 0 km/h, 1 mph
        int attractSound = 0;     // 0 immer, 1 jede vierte Runde, 2 aus
        bool bgmInGame = true, scream = true, siren = true;
        int bgmVolume = 20, effectsVolume = 20; // 0..30
        // Lampen und Lenkradmotor für Lampenprogramme (td3_outputs.h): 0 aus, 1 Windows (MameHooker), 2 Netzwerk (Hook Of The Reaper)
        int outputMode = 0;
        int outputPort = 8000;
        std::string outputGame = "thrild3j"; // so heißt das Spiel in MAME
        // Verbund (td3_link.h): 0 aus, 1 Gastgeber, 2 beitreten. networkId: NETWORK ID dieses Automaten, steht in network.xml
        int linkMode = 0;
        std::string linkAddress = "auto"; // auto: der Gast sucht den Gastgeber im lokalen Netz
        int linkPort = 5790;
        int networkId = 1;
        // Hinweise im Bild, was die Verbindung tut (td3_host.cpp, linkNotice): online, im lokalen Netz, und der Ping dauernd
        bool linkNotices = true, linkNoticesLan = false, linkShowPing = false;
        bool linkSmooth = true; // ungleichmäßig ankommende Pakete gleichmäßig ans Spiel geben (td3_link.h)
        std::string playerName = "Player"; // im Raum des Launchers
        bool upnp = true;                  // ein Raum bittet den Router, den Port weiterzuleiten
        std::string lobby;                 // Adresse einer Raumliste (td3_room.h), leer: keine
        bool roomsShow = true;             // öffentliche Räume (td3_reach.h): die Liste der gerade offenen Räume im Launcher
        bool roomsNotice = true;           // ... und eine Zeile über dem Bild des Spiels, wenn einer öffnet
        std::string roomsServer = "https://ntfy.sh"; // der ntfy-Server, der die Liste trägt
        // [digital], [gamepad], [analog], [keyboard_analog], [controls], [ffb]
        ControlSettings controls;
        FfbSettings ffb;

        // Native: das Bild des Automaten. NativeHigh: dasselbe Spiel ohne zusätzliche Effekte, nur in hoher Auflösung
        // und sauber gefiltert. Upgraded: dazu Licht, Wetter und die übrigen Effekte, in drei Stufen nach Leistung.
        enum Preset
        {
            Native,
            NativeHigh,
            UpgradedLow,
            UpgradedMedium,
            UpgradedHigh,
            PresetCount,
        };
        enum Detail
        {
            Custom = -1,
            Low,
            Medium,
            High,
            Ultra,
            DetailCount,
        };
        // Auflösung, Filterung und die Effekte, die Leistung kosten, mit ihrer Qualität. Wie stark ein Effekt ist, bleibt,
        // wenn er schon an ist.
        void applyDetail(Detail detail);
        Detail detail() const;
        void applyPreset(Preset preset);
        bool isPreset(Preset preset) const;

        bool load(const std::string &path);
        bool save(const std::string &path) const;
        void apply(PS2HostVideo &video) const;
        // Übernimmt die Optionen des Testmenüs aus der config.xml des Spiels (dieselben, die der Launcher einträgt), damit
        // Testmenü und Launcher dieselben Werte zeigen. false: Datei fehlt oder nichts geändert.
        bool readGameConfig(const std::string &configXml);
        // Trägt sie in den Inhalt einer config.xml ein; false: das ist keine (der Eintrag language fehlt).
        bool patchGameConfig(std::vector<uint8_t> &data) const;
        // Trägt sie in eine vorhandene config.xml ein (Speichern im Launcher); eine fehlende legt das Spiel selbst an.
        bool writeGameConfig(const std::string &configXml) const;
    };

    // Die config.xml des Spiels vom Ordner des Spiels aus (TD3_SAVE_DIR oder ../save).
    std::string gameConfigPath();
    // Vom Spiel gesetzt, wenn es die config.xml neu geschrieben hat (Testmenü: SAVE AND EXIT); das Pause-Menü holt sie dann.
    extern std::atomic<bool> g_gameConfigChanged;

    // TD3_INI oder, vom Ordner des Spiels aus (work/elf), die Datei im Projektordner.
    std::string settingsPath();

    // Ein Bild, das als RCDATA in der EXE steckt (launcher.rc, td3_icon.rc); leer, wenn es fehlt.
    std::span<const uint8_t> exeResource(const wchar_t *name);
}
