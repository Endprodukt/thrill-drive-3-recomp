#include "td3_link.h"
#include "td3_room.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <thread>

#pragma comment(lib, "ws2_32.lib")

namespace
{
    constexpr uint8_t kVersion = td3::kLinkVersion;
    // Ein Datagramm: "TD3L", Version, Absender, Art (0 Verwaltung, 1 Daten), Lauf des Absenders (wechselt mit jedem
    // Spielstart), Nummer des Datagramms auf diesem Weg (4 Bytes: daran misst die Gegenseite den Verlust). Daten: ein oder
    // mehrere Pakete des Spiels, je Ziel, Folgenummer des Absenders (4), Sendezeit in ms (4), Länge (2), Inhalt. Kleine
    // Pakete (Anmeldung, Auswahl) fahren in den nächsten Datagrammen noch einmal mit: geht eines verloren, kommt sein
    // Inhalt mit dem folgenden. Ein älteres oder doppeltes Paket eines Absenders wird verworfen: am Kabel kommen sie nie
    // vertauscht, und das Spiel nimmt einen Automaten aus dem Verbund, dessen Pakete durcheinander kommen (geprüft mit
    // Schwankung im Prüfschalter). Ein Rennpaket ist der ganze Stand und wird nur auf einer Leitung mit Verlust doppelt
    // geschickt.
    constexpr size_t kHeader = 12, kRecord = 11;
    constexpr uint8_t kBroadcast = 255, kControl = 0, kData = 1;
    constexpr int kPeers = 8; // IDs 1..4 im Spiel; Platz für Fehleinstellungen bis 8
    constexpr size_t kMaxData = 1800;
    constexpr size_t kSmall = 256, kDatagram = 1300; // was noch einmal mitfährt, und bis zu welcher Größe des Datagramms
    constexpr size_t kRepeats = 3;
    constexpr int kRepeatAge = 1500;   // ms: älter fährt nichts mehr mit
    constexpr int kCopyLoss = 3;       // Prozent Verlust, ab denen jedes Datagramm zweimal geht
    constexpr int kCopyDelay = 8;      // ms zwischen beiden (Verluste kommen in Bündeln)
    constexpr int kMaxHold = 120;      // ms, die ein Paket höchstens zurückgehalten wird, um die Schwankung zu glätten
    constexpr int kSteadyBelow = 8;    // ms Schwankung, unter denen nichts zurückgehalten wird (lokales Netz)
    // Beide Seiten müssen dasselbe Programm haben: die Pakete des Spiels sind dieselben, die Zusätze hier vielleicht nicht
    const char *const kProgram = "td3-" __DATE__;

    using Clock = std::chrono::steady_clock;
    using Ms = std::chrono::milliseconds;

    int envInt(const char *name)
    {
        const char *v = std::getenv(name);
        return v ? std::atoi(v) : 0;
    }

    uint32_t nowMs() { return static_cast<uint32_t>(std::chrono::duration_cast<Ms>(Clock::now().time_since_epoch()).count()); }
    int since(Clock::time_point then) { return static_cast<int>(std::min<long long>(std::chrono::duration_cast<Ms>(Clock::now() - then).count(), 1000000)); }

    void put32(std::vector<uint8_t> &to, uint32_t value)
    {
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&value);
        to.insert(to.end(), bytes, bytes + 4);
    }

    std::string text(const sockaddr_in &a)
    {
        char ip[64] = {};
        inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
        return std::string(ip) + ":" + std::to_string(ntohs(a.sin_port));
    }

    bool same(const sockaddr_in &a, const sockaddr_in &b) { return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port; }

    // Eine Adresse im eigenen Netz (auch dieser PC und ein virtuelles Netz), nicht im Internet
    bool localAddress(const sockaddr_in &a)
    {
        const uint32_t ip = ntohl(a.sin_addr.s_addr);
        return (ip >> 24) == 10 || (ip >> 24) == 127 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE;
    }

    // Ein Weg zu einem anderen Spiel (Gast: zum Gastgeber; Gastgeber: zu jedem Gast)
    struct Hop
    {
        uint32_t out = 0;             // Nummer des letzten Datagramms dorthin
        bool any = false;
        uint32_t top = 0;             // die höchste Nummer von dort
        uint32_t got = 0, expected = 0;
        Clock::time_point counted{};
        int lossIn = 0;               // Prozent, hier gemessen
        int lossOut = 0;              // Prozent, wie die Gegenseite sie misst
        Clock::time_point copies{};   // bis dahin geht jedes Datagramm zweimal
        int rtt[4] = {-1, -1, -1, -1};
        int rttCount = 0;

        // false: schon einmal angekommen (die zweite Ausfertigung)
        bool arrived(uint32_t number)
        {
            const auto now = Clock::now();
            if (!any)
            {
                any = true;
                top = number;
                counted = now;
                got = expected = 1;
                return true;
            }
            const int32_t ahead = static_cast<int32_t>(number - top);
            if (ahead <= 0)
                return ahead != 0;
            expected += static_cast<uint32_t>(ahead);
            ++got;
            top = number;
            // (ab 40 Datagrammen oder nach fünf Sekunden; ein Mittel mit dem Wert davor)
            if (expected >= 40 || (expected >= 5 && now - counted > std::chrono::seconds(5)))
            {
                lossIn = (lossIn + static_cast<int>(100u * (expected - std::min(got, expected)) / expected) + 1) / 2;
                got = expected = 0;
                counted = now;
            }
            return true;
        }

        void told(int loss)
        {
            lossOut = loss;
            if (loss >= kCopyLoss || (loss >= 1 && Clock::now() < copies))
                copies = Clock::now() + std::chrono::seconds(30);
        }

        void measured(int ms)
        {
            rtt[rttCount++ & 3] = std::max(0, ms);
        }

        // die kürzeste der letzten vier Messungen: was die Leitung braucht, ohne das Warten der Programme
        int ping() const
        {
            int best = -1;
            for (const int value : rtt)
                if (value >= 0 && (best < 0 || value < best))
                    best = value;
            return best;
        }
    };

    // Was ein Absender schickt, gleichmäßig weitergegeben: die Pakete kommen über das Internet in ungleichen Abständen,
    // das Spiel setzt die anderen Autos aber dorthin, wo das letzte Paket sie sah. Jedes Paket wird so lange gehalten,
    // wie die Leitung zuletzt schwankte (auf einer ruhigen Leitung gar nicht).
    struct Stream
    {
        bool any = false;
        int32_t low[2] = {};          // die kleinste Laufzeit (Ankunft - Sendezeit) in diesem und im vorigen Abschnitt
        Clock::time_point turned{};
        uint8_t late[64] = {};        // wie viel später als das schnellste die letzten Pakete kamen, ms
        int count = 0;
        int hold = 0;                 // ms
        Clock::time_point lastDue{}, lastArrival{};
        uint32_t lastSent = 0;
        float unevenIn = 0.0f, unevenOut = 0.0f; // ms: wie weit die Abstände von denen des Absenders abweichen, bei der Ankunft und wie weitergegeben

        Clock::time_point due(uint32_t sent, bool smooth)
        {
            const auto now = Clock::now();
            const int32_t delta = static_cast<int32_t>(nowMs() - sent);
            if (!any || now - turned > std::chrono::seconds(5))
            {
                low[1] = any ? low[0] : delta;
                low[0] = delta;
                turned = now;
                any = true;
            }
            low[0] = std::min(low[0], delta);
            const int lateness = std::clamp(delta - std::min(low[0], low[1]), 0, 255);
            late[count++ & 63] = static_cast<uint8_t>(lateness);
            const int n = std::min(count, 64);
            uint8_t sorted[64];
            std::copy(late, late + n, sorted);
            std::sort(sorted, sorted + n);
            int target = n >= 8 ? sorted[n * 9 / 10] : 0;
            target = target < kSteadyBelow ? 0 : std::min(target, kMaxHold);
            hold += std::clamp(target - hold, -1, 4); // schnell hinauf, langsam herunter
            Clock::time_point at = smooth ? now + Ms(hold - lateness) : now;
            at = std::max(at, lastDue); // nie vor dem vorigen
            if (count > 1)
            {
                const auto apart = [&](Clock::time_point a, Clock::time_point b) {
                    return std::fabs(std::chrono::duration<float, std::milli>(a - b).count() - static_cast<float>(static_cast<int32_t>(sent - lastSent)));
                };
                unevenIn += (std::min(apart(now, lastArrival), 500.0f) - unevenIn) / 32.0f;
                unevenOut += (std::min(apart(at, lastDue), 500.0f) - unevenOut) / 32.0f;
            }
            lastArrival = now;
            lastSent = sent;
            lastDue = at;
            return at;
        }
    };

    struct Peer
    {
        sockaddr_in address{};
        Clock::time_point seen{};
        bool lost = false;
        Hop hop;
        uint8_t phase = 0;
        std::string name;
    };

    // Gast: was der Gastgeber über die Automaten sagt
    struct Other
    {
        Clock::time_point told{};
        uint8_t phase = 0;
        bool host = false;       // der Gastgeber selbst
        int ping = -1, loss = 0; // zwischen dem Gastgeber und diesem Automaten
        std::string name;
    };

    struct Arrival
    {
        Clock::time_point due;
        sockaddr_in from;
        std::vector<uint8_t> bytes;
    };

    struct Record
    {
        uint8_t to = 0;
        uint32_t number = 0, time = 0;
        std::vector<uint8_t> data;
    };

    struct Held
    {
        td3::LinkPacket packet;
        Clock::time_point due;
    };

    struct Resend
    {
        Clock::time_point due;
        sockaddr_in to;
        std::vector<uint8_t> bytes;
    };

    struct Link
    {
        int mode = 0, port = 0;
        uint8_t own = 1, session = 0, phase = 0;
        bool searching = false, smooth = true;
        SOCKET sock = INVALID_SOCKET;
        sockaddr_in host{};
        std::string hostName, name;
        std::thread thread;
        std::atomic<bool> quit{false};
        std::mutex mutex;
        std::deque<Held> inbox;
        Peer peer[kPeers + 1]{};
        Other other[kPeers + 1]{};
        Stream stream[kPeers + 1]{};
        Hop hostHop;
        Clock::time_point hostSeen{}, started{};
        std::string problem;
        std::deque<Record> recent; // die letzten kleinen eigenen Pakete
        std::deque<Resend> resend;
        // Prüfschalter (Umgebung)
        int lag = 0, jitter = 0, loss = 0, dup = 0;
        std::mt19937 random{12345};
        std::multimap<Clock::time_point, Arrival> waiting;
        Clock::time_point lastDue{};
        // Zähler für network.log
        uint64_t packetsIn = 0, packetsOut = 0, bytesIn = 0, bytesOut = 0, impairedDrops = 0, inboxDrops = 0, recovered = 0;
        int longestGap = 0;
        Clock::time_point lastData{};
        bool hostLost = false;
        sockaddr_in refused{}; // zuletzt abgewiesen, nur fürs Log
        uint32_t sequence = 0;               // die eigenen Pakete
        uint32_t lastSequence[kPeers + 1]{}; // das letzte angenommene Paket je Absender
        int lastSession[kPeers + 1]{};       // dessen Lauf + 1 (0: noch nichts)
        uint64_t staleDrops = 0;

        void sendTo(const sockaddr_in &to, const uint8_t *packet, size_t size)
        {
            if (sendto(sock, reinterpret_cast<const char *>(packet), static_cast<int>(size), 0, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) == static_cast<int>(size))
            {
                ++packetsOut;
                bytesOut += size;
            }
        }

        std::vector<uint8_t> header(uint8_t from, uint8_t kind) const { return {'T', 'D', '3', 'L', kVersion, from, kind, session, 0, 0, 0, 0}; }

        void control(const sockaddr_in &to, const std::string &body)
        {
            std::vector<uint8_t> packet = header(own, kControl);
            packet.insert(packet.end(), body.begin(), body.end());
            sendTo(to, packet.data(), packet.size());
        }

        // 'H', Zeit, hier gemessener Verlust, was dieses Spiel gerade tut, Name, Programm
        void hello(const sockaddr_in &to, const Hop &hop)
        {
            const uint32_t now = nowMs();
            std::string body = "H";
            body.append(reinterpret_cast<const char *>(&now), 4);
            body += static_cast<char>(hop.lossIn);
            body += static_cast<char>(phase);
            body += static_cast<char>(name.size());
            body += name;
            body += kProgram;
            control(to, body);
        }

        // 'A', die Zeit zurück (Ping), der hier gemessene Verlust
        void answer(const sockaddr_in &to, const uint8_t *time, const Hop &hop)
        {
            std::string body = "A";
            body.append(reinterpret_cast<const char *>(time), 4);
            body += static_cast<char>(hop.lossIn);
            control(to, body);
        }

        bool known(int id) const { return id >= 1 && id <= kPeers && peer[id].address.sin_port != 0; }
        bool here(int id) const { return known(id) && !peer[id].lost; }

        // Ein Datagramm mit Daten auf einen Weg: mit dessen Nummer, auf einer Leitung mit Verlust gleich noch einmal
        void sendData(Hop &hop, const sockaddr_in &to, std::vector<uint8_t> &bytes)
        {
            const uint32_t number = ++hop.out;
            std::memcpy(bytes.data() + 8, &number, 4);
            sendTo(to, bytes.data(), bytes.size());
            if (Clock::now() < hop.copies && resend.size() < 256)
                resend.push_back({Clock::now() + Ms(kCopyDelay), to, bytes});
        }

        // Gastgeber: der Stand aller Automaten an jeden Gast: 'R', dann je Automat ID, was er tut (LinkPhase), Ping zum Gastgeber
        // (2 Bytes, 0xFFFF unbekannt), Verlust, Name
        void roster()
        {
            std::string body = "R";
            for (int id = 1; id <= kPeers; ++id)
                if (id == own || here(id))
                {
                    const Peer &p = peer[id];
                    const int ping = id == own ? 0 : p.hop.ping();
                    const uint16_t shown = ping < 0 ? 0xFFFF : static_cast<uint16_t>(std::min(ping, 60000));
                    const std::string &who = id == own ? name : p.name;
                    body += static_cast<char>(id);
                    body += static_cast<char>(id == own ? phase | 0x80 : p.phase & 0x7F); // (Bit 7: der Gastgeber)
                    body.append(reinterpret_cast<const char *>(&shown), 2);
                    body += static_cast<char>(id == own ? 0 : std::max(p.hop.lossIn, p.hop.lossOut));
                    body += static_cast<char>(who.size());
                    body += who;
                }
            for (int id = 1; id <= kPeers; ++id)
                if (id != own && here(id))
                    control(peer[id].address, body);
        }

        void deliver(const uint8_t *data, size_t size, uint8_t from, uint32_t sent)
        {
            const auto now = Clock::now();
            if (lastData != Clock::time_point{})
                longestGap = std::max(longestGap, static_cast<int>(std::chrono::duration_cast<Ms>(now - lastData).count()));
            lastData = now;
            if (inbox.size() >= 256)
            {
                inbox.pop_front(); // jedes Paket ist ein Stand des Automaten: der älteste geht
                ++inboxDrops;
            }
            inbox.push_back({{std::vector<uint8_t>(data, data + size), from}, stream[from].due(sent, smooth)});
        }

        // Gastgeber: Steuerpaket eines Gasts
        void hostControl(const uint8_t *body, size_t size, uint8_t sender, const sockaddr_in &from)
        {
            Peer &p = peer[sender];
            const auto now = Clock::now();
            if (body[0] == 'H' && size >= 8 && size >= 8u + body[7])
            {
                const std::string program(reinterpret_cast<const char *>(body + 8 + body[7]), size - 8 - body[7]);
                if (program != kProgram)
                {
                    if (!same(refused, from)) // einmal, nicht bei jedem Gruß
                        room::log("link: cabinet %u at %s has another version (%s, here %s) - turned away", sender, text(from).c_str(), program.c_str(), kProgram);
                    refused = from;
                    control(from, std::string("V") + kProgram);
                    return;
                }
                if (known(sender) && !same(p.address, from) && now - p.seen < std::chrono::seconds(3))
                {
                    if (!same(refused, from)) // einmal, nicht bei jedem Gruß
                        room::log("link: cabinet number %u is used by %s and %s - the second is turned away", sender, text(p.address).c_str(), text(from).c_str());
                    refused = from;
                    control(from, "D");
                    return;
                }
                if (!known(sender) || p.lost || !same(p.address, from))
                {
                    room::log("link: cabinet %u joined from %s", sender, text(from).c_str());
                    p.hop = Hop{};
                }
                p.address = from;
                p.seen = now;
                p.lost = false;
                p.hop.told(body[5]);
                p.phase = body[6];
                p.name.assign(reinterpret_cast<const char *>(body + 8), body[7]);
                answer(from, body + 1, p.hop);
            }
            else if (body[0] == 'A' && size >= 5 && known(sender) && same(p.address, from))
            {
                uint32_t sent;
                std::memcpy(&sent, body + 1, 4);
                p.hop.measured(static_cast<int>(nowMs() - sent));
                p.seen = now;
            }
            else if (body[0] == 'B' && known(sender) && same(p.address, from))
            {
                room::log("link: cabinet %u has left", sender);
                p = Peer{};
            }
        }

        // Gast: Steuerpaket des Gastgebers
        void guestControl(const uint8_t *body, size_t size)
        {
            const auto now = Clock::now();
            if (body[0] == 'A' && size >= 6)
            {
                uint32_t sent;
                std::memcpy(&sent, body + 1, 4);
                if (hostSeen == Clock::time_point{} || now - hostSeen > std::chrono::seconds(3))
                {
                    room::log("link: the host at %s answers, this is cabinet %u", text(host).c_str(), own);
                    hostHop = Hop{};
                }
                hostHop.measured(static_cast<int>(nowMs() - sent));
                hostHop.told(body[5]);
                hostSeen = now;
                problem.clear();
            }
            else if (body[0] == 'H' && size >= 5)
            {
                answer(host, body + 1, hostHop);
                hostSeen = now;
            }
            else if (body[0] == 'R')
            {
                hostSeen = now;
                for (size_t at = 1; at + 6 <= size && at + 6 + body[at + 5] <= size; at += 6 + body[at + 5])
                {
                    const int id = body[at];
                    if (id < 1 || id > kPeers)
                        continue;
                    uint16_t ping;
                    std::memcpy(&ping, body + at + 2, 2);
                    other[id] = {now, static_cast<uint8_t>(body[at + 1] & 0x7F), (body[at + 1] & 0x80) != 0, ping == 0xFFFF ? -1 : ping, body[at + 4],
                                 std::string(reinterpret_cast<const char *>(body + at + 6), body[at + 5])};
                }
            }
            else if (body[0] == 'V')
            {
                const std::string what = "The host has another version of Thrill Drive 3 Recomp (" + std::string(reinterpret_cast<const char *>(body + 1), size - 1) + ").";
                if (problem != what)
                    room::log("link: turned away by the host: other version (%s, here %s)", what.c_str(), kProgram);
                problem = what;
            }
            else if (body[0] == 'D')
            {
                const std::string what = "Another cabinet uses NETWORK ID " + std::to_string(own) + ": each needs its own (menu, Network / Link).";
                if (problem != what)
                    room::log("link: turned away by the host: cabinet number %u is in use", own);
                problem = what;
            }
            else if (body[0] == 'B')
            {
                room::log("link: the host has ended its game");
                hostSeen = {};
                for (Other &o : other)
                    o = Other{};
            }
        }

        void process(const Arrival &a)
        {
            const uint8_t *buffer = a.bytes.data();
            const size_t n = a.bytes.size();
            // Raumsuche im lokalen Netz (Gast mit "auto", auch der Launcher): der Gastgeber antwortet
            const size_t question = std::strlen(room::kLanQuestion);
            if (n == question && std::memcmp(buffer, room::kLanQuestion, question) == 0)
            {
                if (mode == 1)
                {
                    int players = 1;
                    for (int id = 1; id <= kPeers; ++id)
                        players += here(id) && id != own;
                    const std::string answer = room::lan_answer("td3", port, 4, players, "Thrill Drive 3");
                    sendto(sock, answer.data(), static_cast<int>(answer.size()), 0, reinterpret_cast<const sockaddr *>(&a.from), sizeof(a.from));
                }
                return;
            }
            if (searching && n > 8 && std::memcmp(buffer, "TD3ROOM1|", 9) == 0)
            {
                host = a.from; // die Antwort kommt vom Gastgeber selbst; sein Port ist der Port der Einstellung
                host.sin_port = htons(static_cast<u_short>(port));
                searching = false;
                room::log("link: found the host in the local network at %s", text(host).c_str());
                return;
            }
            if (n < 5 || std::memcmp(buffer, "TD3L", 4) != 0)
                return;
            const std::lock_guard lock(mutex);
            if (buffer[4] != kVersion)
            {
                // ein Spiel mit einer anderen Fassung der Verbindung: es versteht dieses nicht und dieses es nicht
                const std::string what = "The other game has another version of Thrill Drive 3 Recomp: all players need the same.";
                if (problem != what)
                    room::log("link: a game at %s speaks version %u of the link, this one %u", text(a.from).c_str(), buffer[4], kVersion);
                problem = what;
                return;
            }
            if (n < kHeader)
                return;
            const uint8_t sender = buffer[5];
            if (sender < 1 || sender > kPeers)
                return;
            if (sender == own)
            {
                // ein Gast mit der Nummer des Gastgebers: er erfährt es, sonst wartet er ohne Grund
                if (buffer[6] == kControl && n > kHeader && mode == 1 && buffer[kHeader] == 'H')
                {
                    if (!same(refused, a.from))
                        room::log("link: the game at %s has this host's cabinet number %u - turned away", text(a.from).c_str(), own);
                    refused = a.from;
                    control(a.from, "D");
                }
                else if (buffer[6] == kControl && n > kHeader && mode == 2 && same(a.from, host) && buffer[kHeader] == 'D')
                    guestControl(buffer + kHeader, n - kHeader);
                return;
            }
            if (buffer[6] == kControl)
            {
                if (n > kHeader && (mode == 1 || same(a.from, host)))
                    (mode == 1 ? hostControl(buffer + kHeader, n - kHeader, sender, a.from) : guestControl(buffer + kHeader, n - kHeader));
                return;
            }
            uint32_t number;
            std::memcpy(&number, buffer + 8, 4);
            // Gastgeber: nur von angemeldeten Gästen, von der Adresse, mit der sie sich gemeldet haben
            if (mode == 1 ? !here(sender) || !same(peer[sender].address, a.from) : !same(a.from, host))
                return;
            if (mode == 1)
                peer[sender].seen = Clock::now();
            else
                hostSeen = Clock::now();
            if (!(mode == 1 ? peer[sender].hop : hostHop).arrived(number))
                return; // die zweite Ausfertigung
            if (lastSession[sender] != buffer[7] + 1)
            {
                // ein neu gestartetes Spiel zählt von vorn
                lastSession[sender] = buffer[7] + 1;
                lastSequence[sender] = 0;
                stream[sender] = Stream{};
            }
            uint32_t targets = 0; // Gastgeber: für wen etwas Neues dabei ist, Bit n = ID n
            for (size_t at = kHeader; at + kRecord <= n;)
            {
                const uint8_t to = buffer[at];
                uint32_t sequence, sent;
                std::memcpy(&sequence, buffer + at + 1, 4);
                std::memcpy(&sent, buffer + at + 5, 4);
                const size_t size = buffer[at + 9] | static_cast<size_t>(buffer[at + 10]) << 8;
                at += kRecord;
                if (at + size > n)
                    break;
                const bool last = at + size + kRecord > n; // das neue Paket; die davor fuhren schon einmal mit
                if (lastSequence[sender] && static_cast<int32_t>(sequence - lastSequence[sender]) <= 0)
                    staleDrops += last; // älter als das letzte oder doppelt
                else
                {
                    lastSequence[sender] = sequence;
                    recovered += !last;
                    targets |= to == kBroadcast ? ~0u : 1u << (to & 31);
                    if (to == kBroadcast || to == own)
                        deliver(buffer + at, size, sender, sent);
                }
                at += size;
            }
            if (mode == 1 && targets)
            {
                std::vector<uint8_t> copy = a.bytes;
                for (int id = 1; id <= kPeers; ++id)
                    if (id != sender && id != own && here(id) && (targets & 1u << id))
                        sendData(peer[id].hop, peer[id].address, copy);
            }
        }

        void receive()
        {
            uint8_t buffer[4096];
            for (;;)
            {
                sockaddr_in from{};
                int fromSize = sizeof(from);
                const int n = recvfrom(sock, reinterpret_cast<char *>(buffer), sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&from), &fromSize);
                if (n <= 0)
                    return;
                ++packetsIn;
                bytesIn += static_cast<uint64_t>(n);
                Arrival a{Clock::now(), from, std::vector<uint8_t>(buffer, buffer + n)};
                if (!lag && !jitter && !loss && !dup)
                {
                    process(a);
                    continue;
                }
                if (loss && static_cast<int>(random() % 100) < loss)
                {
                    ++impairedDrops;
                    continue;
                }
                const int copies = dup && static_cast<int>(random() % 100) < dup ? 2 : 1;
                for (int k = 0; k < copies; ++k)
                {
                    const int extra = jitter ? static_cast<int>(random() % static_cast<unsigned>(2 * jitter + 1)) - jitter : 0;
                    // wie in einer Leitung: ein Paket überholt das vorige nicht, es staut sich dahinter
                    a.due = std::max(lastDue, Clock::now() + Ms(std::max(0, lag + extra)));
                    lastDue = a.due;
                    waiting.emplace(a.due, a);
                }
            }
        }

        void report()
        {
            std::string peers;
            {
                const std::lock_guard lock(mutex);
                int hold = 0;
                float in = 0.0f, out = 0.0f;
                for (const Stream &s : stream)
                {
                    hold = std::max(hold, s.hold);
                    in = std::max(in, s.unevenIn);
                    out = std::max(out, s.unevenOut);
                }
                for (int id = 1; id <= kPeers; ++id)
                    if (mode == 1 && known(id))
                        peers += " " + std::to_string(id) + (peer[id].lost ? "(lost)" : "(ping " + std::to_string(peer[id].hop.ping()) + " ms, lost " + std::to_string(peer[id].hop.lossIn) + " % in " +
                                                                                                std::to_string(peer[id].hop.lossOut) + " % out)");
                if (mode == 2)
                    peers = hostSeen != Clock::time_point{} && Clock::now() - hostSeen < std::chrono::seconds(3)
                                ? " host ping " + std::to_string(hostHop.ping()) + " ms, lost " + std::to_string(hostHop.lossIn) + " % in " + std::to_string(hostHop.lossOut) + " % out"
                                : " host not reached";
                peers += "; uneven by " + std::to_string(static_cast<int>(in + 0.5f)) + " ms on arrival, " + std::to_string(static_cast<int>(out + 0.5f)) + " ms as passed on (held " + std::to_string(hold) + " ms)";
            }
            room::log("link: in %llu / out %llu packets, %llu / %llu KB, longest pause %d ms, dropped %llu (queue) %llu (old or twice) %llu (test switch), %llu made up, cabinets:%s",
                      static_cast<unsigned long long>(packetsIn), static_cast<unsigned long long>(packetsOut),
                      static_cast<unsigned long long>(bytesIn / 1024), static_cast<unsigned long long>(bytesOut / 1024), longestGap,
                      static_cast<unsigned long long>(inboxDrops), static_cast<unsigned long long>(staleDrops), static_cast<unsigned long long>(impairedDrops),
                      static_cast<unsigned long long>(recovered), peers.c_str());
            longestGap = 0;
        }

        void run()
        {
            Clock::time_point beat{}, search{}, logged = Clock::now();
            while (!quit)
            {
                const auto now = Clock::now();
                // Gast: bis der Gastgeber antwortet viermal je Sekunde, dann jede Sekunde
                const bool reached = mode == 2 && hostSeen != Clock::time_point{} && now - hostSeen < std::chrono::seconds(3);
                if (now - beat > (mode == 2 && !reached ? Ms(250) : Ms(1000)))
                {
                    beat = now;
                    const std::lock_guard lock(mutex);
                    if (mode == 2 && !searching)
                    {
                        hello(host, hostHop);
                        if (hostSeen != Clock::time_point{} && !hostLost && now - hostSeen > std::chrono::seconds(5))
                        {
                            hostLost = true; // wieder da: "answers" (hostSeen älter als 3 s)
                            room::log("link: the host not heard for 5 s (connection lost?)");
                        }
                        else if (hostLost && now - hostSeen < std::chrono::seconds(2))
                            hostLost = false;
                    }
                    if (mode == 1)
                    {
                        for (int id = 1; id <= kPeers; ++id)
                            if (known(id))
                            {
                                if (!peer[id].lost && now - peer[id].seen > std::chrono::seconds(5))
                                {
                                    peer[id].lost = true;
                                    room::log("link: cabinet %u not heard for 5 s (connection lost?)", id);
                                }
                                if (!peer[id].lost)
                                    hello(peer[id].address, peer[id].hop);
                            }
                        roster();
                    }
                }
                if (searching && now - search > std::chrono::seconds(1))
                {
                    search = now;
                    sockaddr_in all{};
                    all.sin_family = AF_INET;
                    all.sin_port = htons(static_cast<u_short>(port));
                    all.sin_addr.s_addr = INADDR_BROADCAST;
                    sendto(sock, room::kLanQuestion, static_cast<int>(std::strlen(room::kLanQuestion)), 0, reinterpret_cast<const sockaddr *>(&all), sizeof(all));
                }
                if (now - logged > std::chrono::seconds(10))
                {
                    logged = now;
                    report();
                }
                // Was der Prüfschalter zurückhält, sobald es fällig ist
                while (!waiting.empty() && waiting.begin()->first <= now)
                {
                    const Arrival a = std::move(waiting.begin()->second);
                    waiting.erase(waiting.begin());
                    process(a);
                }
                bool more;
                {
                    // die zweiten Ausfertigungen
                    const std::lock_guard lock(mutex);
                    while (!resend.empty() && resend.front().due <= now)
                    {
                        sendTo(resend.front().to, resend.front().bytes.data(), resend.front().bytes.size());
                        resend.pop_front();
                    }
                    more = !resend.empty();
                }
                fd_set read;
                FD_ZERO(&read);
                FD_SET(sock, &read);
                timeval wait{0, waiting.empty() && !more ? 10000 : 1000};
                if (select(0, &read, nullptr, nullptr, &wait) > 0)
                    receive();
            }
        }

        void stop()
        {
            if (thread.joinable())
            {
                quit = true;
                thread.join();
            }
            if (sock != INVALID_SOCKET)
            {
                // Abmelden, damit die anderen nicht erst nach Sekunden merken, dass dieser Automat fehlt
                if (mode == 2 && !searching)
                    control(host, "B");
                else if (mode == 1)
                    for (int id = 1; id <= kPeers; ++id)
                        if (known(id))
                            control(peer[id].address, "B");
                report();
                room::log("link: ended");
                closesocket(sock);
                sock = INVALID_SOCKET;
                WSACleanup();
            }
            mode = 0;
        }

        ~Link() { stop(); }
    };

    Link g_link;
}

namespace td3
{
    bool startLink(int mode, const std::string &address, int port, uint8_t ownId, const std::string &name, bool smooth)
    {
        g_link.stop();
        g_link.own = ownId;
        g_link.problem.clear();
        if (mode != 1 && mode != 2)
            return false;
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
            return false;
        g_link.port = port;
        g_link.name = name.substr(0, 24);
        g_link.smooth = smooth;
        g_link.session = static_cast<uint8_t>(std::random_device{}());
        g_link.started = Clock::now();
        g_link.lag = std::max(0, envInt("TD3_LINK_LAG"));
        g_link.jitter = std::max(0, envInt("TD3_LINK_JITTER"));
        g_link.loss = std::clamp(envInt("TD3_LINK_LOSS"), 0, 100);
        g_link.dup = std::clamp(envInt("TD3_LINK_DUP"), 0, 100);
        g_link.sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        BOOL yes = TRUE, no = FALSE;
        DWORD done = 0;
        int space = 1 << 18;
        if (g_link.sock != INVALID_SOCKET)
        {
            setsockopt(g_link.sock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&yes), sizeof(yes));
            setsockopt(g_link.sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&space), sizeof(space));
            // (Windows meldet sonst jedes Paket an ein beendetes Spiel als Fehler des nächsten Empfangs)
            WSAIoctl(g_link.sock, _WSAIOW(IOC_VENDOR, 12), &no, sizeof(no), nullptr, 0, &done, nullptr, nullptr);
        }
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_port = htons(static_cast<u_short>(mode == 1 ? port : 0)); // der Gast nimmt irgendeinen freien Port
        local.sin_addr.s_addr = INADDR_ANY;
        bool ok = g_link.sock != INVALID_SOCKET && bind(g_link.sock, reinterpret_cast<sockaddr *>(&local), sizeof(local)) == 0;
        int error = ok ? 0 : WSAGetLastError();
        g_link.searching = false;
        g_link.hostName = address;
        if (ok && mode == 2)
        {
            if (address.empty() || address == "auto")
                g_link.searching = true;
            else
            {
                addrinfo hints{}, *found = nullptr;
                hints.ai_family = AF_INET;
                hints.ai_socktype = SOCK_DGRAM;
                ok = getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &found) == 0 && found;
                if (ok)
                    std::memcpy(&g_link.host, found->ai_addr, sizeof(g_link.host));
                if (found)
                    freeaddrinfo(found);
                if (!ok)
                    error = -1;
            }
        }
        room::log("link: %s %s, UDP port %d, cabinet %u (%s)%s%s", mode == 1 ? "host" : "join", mode == 1 ? "this PC" : g_link.searching ? "(looking in the local network)" : address.c_str(),
                  port, ownId, kProgram, ok ? "" : " - FAILED: ", ok ? "" : error == -1 ? "the address is not known" : room::wsa_text(error).c_str());
        if (g_link.lag || g_link.jitter || g_link.loss || g_link.dup)
            room::log("link: test switch: lag %d ms, jitter %d ms, loss %d %%, duplicates %d %%", g_link.lag, g_link.jitter, g_link.loss, g_link.dup);
        std::printf("[td3:link] %s port %d cabinet %u: %s\n", mode == 1 ? "host" : "join", port, ownId, ok ? "ok" : "failed");
        if (!ok)
        {
            // (das Spiel läuft allein; der Hinweis im Bild sagt, warum)
            g_link.problem = mode == 1 ? "Linked play is off: UDP port " + std::to_string(port) + " could not be opened (" + (error == WSAEADDRINUSE ? "another program uses it" : room::wsa_text(error)) + ")."
                                       : "Linked play is off: the host's address \"" + address + "\" is not known.";
            if (g_link.sock != INVALID_SOCKET)
                closesocket(g_link.sock);
            g_link.sock = INVALID_SOCKET;
            WSACleanup();
            return false;
        }
        u_long nonBlocking = 1;
        ioctlsocket(g_link.sock, FIONBIO, &nonBlocking);
        g_link.mode = mode;
        g_link.quit = false;
        g_link.thread = std::thread([] { g_link.run(); });
        return true;
    }

    void stopLink() { g_link.stop(); }

    bool linkActive() { return g_link.mode != 0; }

    uint8_t linkOwnId() { return g_link.own; }

    void linkSetPhase(LinkPhase phase) { g_link.phase = static_cast<uint8_t>(phase); }

    void linkSend(const uint8_t *data, uint32_t size, uint8_t to)
    {
        if (!g_link.mode || size > kMaxData || g_link.searching)
            return;
        const std::lock_guard lock(g_link.mutex);
        Record record{to, ++g_link.sequence, nowMs(), std::vector<uint8_t>(data, data + size)};
        // target 0: für den Gastgeber (alles); sonst nur, was an diesen Gast geht
        const auto datagram = [&](int target) {
            std::vector<uint8_t> bytes = g_link.header(g_link.own, kData);
            const auto add = [&](const Record &r) {
                bytes.push_back(r.to);
                put32(bytes, r.number);
                put32(bytes, r.time);
                bytes.push_back(static_cast<uint8_t>(r.data.size()));
                bytes.push_back(static_cast<uint8_t>(r.data.size() >> 8));
                bytes.insert(bytes.end(), r.data.begin(), r.data.end());
            };
            size_t total = kHeader + kRecord + record.data.size();
            for (const Record &r : g_link.recent)
                if ((target == 0 || r.to == kBroadcast || r.to == target) && static_cast<int32_t>(record.time - r.time) < kRepeatAge && total + kRecord + r.data.size() <= kDatagram)
                {
                    add(r);
                    total += kRecord + r.data.size();
                }
            add(record);
            return bytes;
        };
        if (g_link.mode == 2)
        {
            std::vector<uint8_t> bytes = datagram(0);
            g_link.sendData(g_link.hostHop, g_link.host, bytes);
        }
        else
            for (int id = 1; id <= kPeers; ++id)
                if (id != g_link.own && g_link.here(id) && (to == kBroadcast || to == id))
                {
                    std::vector<uint8_t> bytes = datagram(id);
                    g_link.sendData(g_link.peer[id].hop, g_link.peer[id].address, bytes);
                }
        if (size <= kSmall)
        {
            g_link.recent.push_back(std::move(record));
            if (g_link.recent.size() > kRepeats)
                g_link.recent.pop_front();
        }
    }

    bool linkReceive(LinkPacket &packet)
    {
        const std::lock_guard lock(g_link.mutex);
        const auto now = Clock::now();
        // das erste, das fällig ist (je Absender in der Reihenfolge der Ankunft)
        for (auto held = g_link.inbox.begin(); held != g_link.inbox.end(); ++held)
            if (held->due <= now)
            {
                packet = std::move(held->packet);
                g_link.inbox.erase(held);
                return true;
            }
        return false;
    }

    LinkStatus linkStatus()
    {
        const std::lock_guard lock(g_link.mutex);
        LinkStatus s;
        s.mode = g_link.mode;
        s.problem = g_link.problem;
        const auto now = Clock::now();
        for (int &p : s.pingMs)
            p = -1;
        if (!g_link.mode)
            return s;
        s.runningMs = since(g_link.started);
        s.silentMs = s.runningMs;
        for (const Stream &stream : g_link.stream)
            s.holdMs = std::max(s.holdMs, stream.hold);
        const auto cabinet = [&](int id, int ping, int loss, uint8_t phase, const std::string &name) {
            s.peers |= 1u << (id - 1);
            s.pingMs[id] = ping;
            s.cabinet[id] = {true, ping, loss, static_cast<LinkPhase>(phase <= static_cast<uint8_t>(LinkPhase::Racing) ? phase : 0), name};
        };
        if (g_link.mode == 2)
        {
            s.searching = g_link.searching;
            s.hostReached = g_link.hostSeen != Clock::time_point{} && now - g_link.hostSeen < std::chrono::seconds(3);
            s.address = g_link.searching ? "" : text(g_link.host);
            s.local = g_link.searching || localAddress(g_link.host);
            if (g_link.searching && s.problem.empty())
                s.problem = "Looking for the host in the local network ...";
            if (g_link.hostSeen != Clock::time_point{})
                s.silentMs = since(g_link.hostSeen);
            if (s.hostReached)
            {
                const int ping = g_link.hostHop.ping(), loss = std::max(g_link.hostHop.lossIn, g_link.hostHop.lossOut);
                s.lossPercent = loss;
                bool told = false;
                for (int id = 1; id <= kPeers; ++id)
                {
                    const Other &o = g_link.other[id];
                    // (die Liste kommt jede Sekunde; auf einer Leitung mit Verlust fehlen auch einmal mehrere hintereinander)
                    if (id == g_link.own || o.told == Clock::time_point{} || now - o.told > std::chrono::seconds(6))
                        continue;
                    // der Gastgeber selbst oder ein anderer Gast: über den Gastgeber dorthin
                    cabinet(id, o.host ? ping : ping < 0 || o.ping < 0 ? -1 : ping + o.ping, o.host ? loss : std::max(loss, o.loss), o.phase, o.name);
                    told = true;
                }
                if (!told)
                    cabinet(1, ping, loss, 0, ""); // (noch keine Liste vom Gastgeber)
            }
        }
        else
        {
            int quiet = -1;
            for (int id = 1; id <= kPeers; ++id)
            {
                const Peer &p = g_link.peer[id];
                if (id == g_link.own || !g_link.here(id))
                    continue;
                const int loss = std::max(p.hop.lossIn, p.hop.lossOut);
                cabinet(id, p.hop.ping(), loss, p.phase, p.name);
                s.lossPercent = std::max(s.lossPercent, loss);
                s.local = s.local && localAddress(p.address);
                quiet = std::max(quiet, since(p.seen));
            }
            if (quiet >= 0)
                s.silentMs = quiet;
        }
        for (int id = 1; id <= kPeers; ++id)
            if (s.cabinet[id].here && s.cabinet[id].pingMs > s.worstPingMs)
                s.worstPingMs = s.cabinet[id].pingMs;
        return s;
    }

    int readNetworkId(const std::string &networkXml)
    {
        std::ifstream in(networkXml, std::ios::binary);
        const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const size_t at = content.find("<id type=\"u8\">");
        if (at == std::string::npos)
            return 1;
        const int id = std::atoi(content.c_str() + at + 14);
        return id >= 1 && id <= 4 ? id : 1;
    }

    bool writeNetworkId(const std::string &networkXml, int id)
    {
        std::string content;
        {
            std::ifstream in(networkXml, std::ios::binary);
            if (!in)
                return false;
            content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        const size_t at = content.find("<id type=\"u8\">");
        const size_t end = at == std::string::npos ? at : content.find("</id>", at);
        if (end == std::string::npos)
            return false;
        content.replace(at + 14, end - at - 14, std::to_string(id));
        std::ofstream out(networkXml, std::ios::binary | std::ios::trunc);
        out << content;
        return static_cast<bool>(out);
    }
}
