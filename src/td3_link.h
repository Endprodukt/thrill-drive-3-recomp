#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace td3
{
    // Verbund mehrerer Automaten (bis zu vier, NETWORK ID 1..4 im Testmenü) über UDP statt des Kabelnetzes: Ein Spiel
    // ist Gastgeber und wartet auf seinem Port, die anderen schicken ihm ihre Pakete, er verteilt sie. Das Spiel selbst
    // sieht wie am Automaten das Netz 192.168.10.<id>, Rundrufe gehen an 192.168.10.255.
    // Ein Datagramm: "TD3L", Version, Absender, Art, dann Verwaltung oder Pakete des Spiels (td3_link.cpp). Verwaltung: 'H'
    // Anmeldung/Lebenszeichen jede Sekunde (Zeit, gemessener Verlust, was das Spiel gerade tut, Name, Programmversion),
    // 'A' Antwort darauf (die Zeit zurück: Ping), 'R' der Gastgeber an alle: wer da ist, was er tut, sein Ping, 'B'
    // Abmeldung, 'V' falsche Version, 'D' Nummer schon vergeben. Ein Gast ohne Adresse ("auto") sucht den Gastgeber im
    // lokalen Netz (td3_room.h: dieselbe Frage wie die Raumsuche des Launchers).
    // Für schwache Leitungen: kleine Pakete fahren im nächsten Datagramm noch einmal mit, ab 3 % Verlust geht jedes
    // Datagramm zweimal, und was ungleichmäßig ankommt, wird gleichmäßig ans Spiel gegeben (smooth).
    // Was geschieht, steht in network.log (td3_room.h), alle zehn Sekunden mit Zählern, Ping und Verlust.
    // Prüfschalter: TD3_LINK_LAG=<ms> (je Weg), TD3_LINK_JITTER=<ms>, TD3_LINK_LOSS=<%>, TD3_LINK_DUP=<%> wirken auf
    // alles, was ankommt.
    constexpr uint8_t kLinkVersion = 4; // Fassung des Protokolls: nur gleiche spielen zusammen

    struct LinkPacket
    {
        std::vector<uint8_t> data;
        uint8_t from = 0;
    };

    // Was ein Spiel gerade tut; die anderen erfahren es (Hinweise im Bild)
    enum class LinkPhase : uint8_t
    {
        Unknown,
        Starting,  // das Spiel startet oder lädt den Vorspann
        Attract,   // Vorspann, niemand spielt
        Selecting, // Strecke und Auto werden gewählt
        Loading,   // das Rennen lädt
        Racing,    // im Rennen oder im Ergebnis
    };

    // mode: 0 aus (das Spiel hört nur sich selbst), 1 Gastgeber, 2 beitreten (address: Name oder IP des Gastgebers, leer
    // oder "auto": im lokalen Netz suchen). ownId: die NETWORK ID dieses Automaten. name: wie der Spieler bei den anderen
    // heißt. smooth: ungleichmäßig ankommende Pakete gleichmäßig weitergeben. false: Port belegt oder Adresse unbekannt
    // (das Spiel läuft dann allein, linkStatus().problem sagt warum).
    bool startLink(int mode, const std::string &address, int port, uint8_t ownId, const std::string &name = "", bool smooth = true);
    void stopLink();
    bool linkActive();
    uint8_t linkOwnId(); // die NETWORK ID, auch ohne Verbund (startLink mit mode 0 setzt sie)
    void linkSetPhase(LinkPhase phase);
    // to: 255 Rundruf oder die ID eines anderen Automaten. Eigene Pakete stellt der Aufrufer selbst zu.
    void linkSend(const uint8_t *data, uint32_t size, uint8_t to);
    // Was angekommen ist; false: nichts.
    bool linkReceive(LinkPacket &packet);

    // Für das Pause-Menü und die Hinweise im Bild
    struct LinkCabinet
    {
        bool here = false;
        int pingMs = -1;      // hin und zurück, von diesem Spiel aus (-1 unbekannt)
        int lossPercent = 0;
        LinkPhase phase = LinkPhase::Unknown;
        std::string name;     // leer: keiner angegeben
    };
    struct LinkStatus
    {
        int mode = 0;
        bool hostReached = false;   // Gast: der Gastgeber hat in den letzten 3 s geantwortet
        bool searching = false;     // Gast: sucht den Gastgeber noch im lokalen Netz
        uint32_t peers = 0;         // wer in den letzten 3 s da war, Bit n = ID n+1
        int pingMs[9] = {};         // zu jedem anderen Automaten (-1 unbekannt)
        LinkCabinet cabinet[9];     // die anderen Automaten, nach ID
        int worstPingMs = -1;       // der längste Ping zu einem von ihnen
        int lossPercent = 0;        // Verlust auf der eigenen Leitung (die schlechtere Richtung)
        int silentMs = 0;           // seit wann nichts mehr von den anderen kam
        int runningMs = 0;          // seit wann der Verbund läuft
        int holdMs = 0;             // wie lange Pakete zum Glätten gehalten werden
        bool local = true;          // alle Adressen liegen im eigenen Netz
        std::string problem;        // falsche Version, Nummer vergeben, Gastgeber nicht gefunden, Port belegt ...
        std::string address;        // Gast: wo der Gastgeber ist
    };
    LinkStatus linkStatus();

    // NETWORK ID (1..4) aus network.xml der Speicherdateien; 1, wenn sie fehlt.
    int readNetworkId(const std::string &networkXml);
    // Setzt sie dort (Launcher); false: Datei fehlt.
    bool writeNetworkId(const std::string &networkXml, int id);
}
