// Die Seiten mit den Einstellungen (Dear ImGui): das Fenster des Launchers und das Menü im Spiel zeichnen dieselben.
#pragma once

#include "td3_controls_page.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace td3
{
    struct Menu
    {
        enum Page
        {
            Home,
            Video,
            Audio,
            Controls,
            Outputs,
            Network,
            About,
            PageCount,
        };
        struct Check // eine Zeile auf der Startseite
        {
            std::string text;
            bool ok = false;
        };

        Settings &settings;
        std::string iniPath;
        std::string configPath; // die config.xml des Spiels: Speichern trägt die Optionen des Testmenüs auch dort ein
        std::string networkPath; // network.xml: Speichern trägt die NETWORK ID dort ein
        bool inGame = false;
        std::string texturesInfo;    // im Spiel: was Export und Texturpacks gerade tun (td3_textures.h)
        bool rescanTextures = false; // im Spiel gedrückt: textures/replace neu einlesen
        Page page = Home;
        bool dirty = false;
        bool busy = false; // offene Auswahlliste oder Eingabefeld, zu dem die Zurück-Taste gehört
        std::string status;
        std::vector<Check> checks;
        bool canPlay = true;
        std::function<void()> setup; // was der Launcher auf der Startseite unter die Prüfungen zeichnet
        std::function<void()> roomPage; // der Launcher: Räume für Spieler anderswo (Network / Link)
        ControlsPage controls;
        bool startedHighResolution = true; // im Spiel: der Renderer, der gerade läuft
        bool startedVulkan = false;

        // Was gewählt wurde; der Aufrufer setzt es zurück.
        bool play = false, quit = false, resume = false, restart = false;

        Menu(Settings &s, std::string ini, InputHub &hub, td3::Controls &input) : settings(s), iniPath(std::move(ini)), controls(s, hub, input) {}
        bool save();
        // Navigation und Seite, füllt das aktuelle ImGui-Fenster
        void draw(float scale, uint64_t logo = 0, float logoAspect = 1.0f);

        // Das Menü im Spiel, für Gamepad und Sofa: eine Tafel am rechten Rand (td3_console_ui.h)
        struct Panel
        {
            bool inPage = false, leaving = false; // eine Seite statt der Liste; die Frage vor dem Beenden
            bool again = false;                   // die Frage gilt dem Neustart
            bool fresh = true;                    // gerade geöffnet: der Zeiger beginnt oben
            int focusNext = 1;                    // im nächsten Bild den Zeiger setzen: 1 Liste, 2 Seite, 3 Frage
            int quiet = 3;                        // so viele Bilder lang ist ein neuer Platz des Zeigers kein Schritt
            unsigned lastLine = 0;
            float width = 0, in = 0, pageIn = 1;
            int videoPart = 0;
        } panel;
        void openPanel();
        bool panelBack(); // Zurück-Taste; false: das Menü schließt
        void drawPanel(float scale, uint64_t logo, float logoAspect);

    private:
        void drawPage(float scale);
    };

    void applyMenuStyle(float scale);

    // Der Ladebildschirm von Launcher und Spiel: das Bild im ganzen Fenster, darunter Text und Balken. progress < 0: ein laufender Balken.
    void drawLoading(uint64_t picture, float pictureAspect, float width, float height, const char *text, const char *hint, float progress);
}
