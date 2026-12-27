// Räume für Spieler anderswo, auf der Seite Network / Link (wie im MidV Recomp): einer öffnet einen Raum, der Launcher bittet
// den Router um den Port (UPnP) und zeigt einen Einladungscode, die anderen treten mit ihm bei (oder finden den Raum im
// lokalen Netz). Startet der Gastgeber, startet jeder Launcher sein Spiel: der Gastgeber als Gastgeber, die anderen mit
// seiner Adresse, jeder mit der Nummer aus dem Raum (TD3_LINK..., td3_host.cpp).
// Öffentliche Räume (td3_reach.h, wie im MidV Recomp): die Liste der gerade offenen Räume kommt über einen ntfy-Server, ohne
// Code; der Weg zum Gastgeber ist eine direkte, versiegelte Leitung durch die Router (td3_tunnel.h), ohne Portfreigabe.
// Der Gast tritt am eigenen Ende der Leitung bei (127.0.0.1), als wäre der Raum im selben Netz.
#include "room_page.h"

#include "td3_console_ui.h"
#include "td3_link.h"
#include "td3_reach.h"
#include "td3_room.h"
#include "td3_waitroom.h"

#include "imgui.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    WaitRoom g_room;
    std::string g_public;      // ein öffentlicher Raum, in dem dieser PC ist oder zu dem er unterwegs ist
    std::string g_publicError; // warum es nicht ging
    bool g_holds = false;      // das gestartete Spiel läuft über die Leitung dieses Launchers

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
}

namespace launcher
{
    void drawRoomPage(td3::Menu &m, float scale)
    {
        td3::Settings &s = m.settings;
        static char name[32], code[128] = "";
        static bool nameRead = false;
        static std::string error;
        static std::vector<room::Found> found;
        static double searched = -100;
        if (!nameRead)
        {
            std::snprintf(name, sizeof(name), "%s", s.playerName.c_str());
            nameRead = true;
        }
        if (!g_room.active())
        {
            ImGui::TextDisabled("Rooms that are open right now are listed here: join with one click. Or open one; the host starts the game for all.");
            ImGui::SetNextItemWidth(300 * scale);
            if (td3::ui::InputText("Your name", name, sizeof(name)))
            {
                s.playerName = *name ? name : "Player";
                m.dirty = true;
            }
            const ImVec4 orange(1, 0.7f, 0.2f, 1);
            if (!g_public.empty())
            {
                // unterwegs zu einem öffentlichen Raum
                ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s",
                                   reach::line() == reach::Line::Asking ? "Asking the host to let you in ..." : "Making the direct connection to the host ...");
                if (ImGui::Button("Cancel", ImVec2(180 * scale, 0)))
                {
                    g_public.clear();
                    reach::leave();
                }
                return;
            }
            // die offenen Räume: die Liste lebt, ein Raum steht da, sobald er öffnet
            const std::vector<reach::Room> open = reach::rooms();
            if (!open.empty() && ImGui::BeginTable("##rooms", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
            {
                const std::string mine = std::to_string(td3::kLinkVersion);
                for (const reach::Room &r : open)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(r.name.empty() ? "Room" : r.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("%d of %d", r.players, r.cabinets);
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted("public");
                    ImGui::TableNextColumn();
                    const char *state = r.playing ? "in a race" : r.full() ? "full" : r.version != mine ? "another version of the game" : nullptr;
                    if (state)
                    {
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextDisabled("%s", state);
                    }
                    else if (ImGui::Button(("Join##" + r.id).c_str()))
                    {
                        error.clear();
                        g_publicError.clear();
                        g_public = r.id;
                        reach::join(r.id, s.upnp);
                    }
                }
                ImGui::EndTable();
            }
            switch (reach::board())
            {
            case reach::Board::Unreachable: ImGui::TextColored(orange, "The list of public rooms is not reached right now. It is tried again by itself."); break;
            case reach::Board::Connecting: ImGui::TextDisabled("Fetching the list of public rooms ..."); break;
            case reach::Board::Off: ImGui::TextDisabled("Public rooms are switched off."); break;
            default: ImGui::TextDisabled(open.empty() ? "Nobody has a room open right now. This list is live: a room is here the moment it opens." : "This list is live."); break;
            }
            if (!g_publicError.empty())
                ImGui::TextColored(orange, "%s", g_publicError.c_str());
            ImGui::Spacing();
            if (s.roomsShow && ImGui::Button("Open a public room", ImVec2(220 * scale, 0)))
            {
                error.clear();
                g_publicError.clear();
                // (der Port des Raums bleibt am Router zu: die Spieler kommen über die Leitung)
                reach::Room r;
                r.game = "td3";
                r.version = std::to_string(td3::kLinkVersion);
                r.name = s.playerName;
                r.cabinets = 4;
                if (!g_room.open(s.linkPort, "td3", s.playerName, 4, false, error))
                    error = "The room could not be opened: " + error + ".";
                else if (!reach::open(r, s.linkPort, s.upnp, "", error))
                {
                    g_room.close();
                    error = "The room could not be opened: " + error + ".";
                }
            }
            if (s.roomsShow)
            {
                help("Everybody sees your room in this list and comes in with one click: no invite code, no port forwarding. The list says your "
                     "name and how many are in, never an address.");
                ImGui::SameLine();
            }
            if (ImGui::Button(s.roomsShow ? "Open a private room" : "Open a room", ImVec2(220 * scale, 0)))
            {
                error.clear();
                if (!g_room.open(s.linkPort, "td3", s.playerName, 4, s.upnp, error))
                    error = "The room could not be opened: " + error + ".";
            }
            help("You are the host (cabinet 1). Your launcher asks the router to let the others in (UDP and TCP port of the local network "
                 "setting below, 5790) and shows the invite code to pass on.");
            ImGui::Spacing();
            ImGui::SetNextItemWidth(300 * scale);
            td3::ui::InputText("Invite code", code, sizeof(code));
            help("The code the host gives you (like K7QF-2M9A-XP3D), or the host's address, also with :port.");
            if (ImGui::Button("Join the room", ImVec2(220 * scale, 0)))
            {
                error.clear();
                std::string address;
                int port = s.linkPort;
                if (!room::invite_decode(code, address, port))
                    error = "That is not an invite code.";
                else if (!g_room.join(address, port, s.playerName, error))
                    error = "Not joined: " + error + ".";
            }
            ImGui::SameLine();
            if (ImGui::Button("Rooms in the local network", ImVec2(260 * scale, 0)))
            {
                found = room::lan_find(s.linkPort, 1500);
                searched = ImGui::GetTime();
            }
            help("Asks the local network for open rooms (for players in the same network, without a code).");
            for (const room::Found &r : found)
            {
                ImGui::PushID(&r);
                if (ImGui::SmallButton("Join"))
                {
                    error.clear();
                    if (!g_room.join(r.address, r.port, s.playerName, error))
                        error = "Not joined: " + error + ".";
                }
                ImGui::PopID();
                ImGui::SameLine();
                ImGui::Text("%s  (%s:%d, %d of %d)", r.name.c_str(), r.address.c_str(), r.port, r.players, r.cabinets);
            }
            if (found.empty() && ImGui::GetTime() - searched < 5)
                ImGui::TextDisabled("No room found in the local network.");
            if (!error.empty())
                ImGui::TextWrapped("%s", error.c_str());
            if (!g_room.note().empty())
                ImGui::TextDisabled("%s", g_room.note().c_str());
            ImGui::Spacing();
            if (ImGui::Checkbox("Show public rooms", &s.roomsShow))
                m.dirty = true;
            help("The list of rooms that are open anywhere, from a public notice board on the internet (ntfy.sh). Off: no connection to it at all.");
            ImGui::SameLine();
            if (ImGui::Checkbox("Say in the game when a room opens", &s.roomsNotice))
                m.dirty = true;
            return;
        }
        // eine Zeile, was gerade ist und was zu tun bleibt
        const size_t here = g_room.members().size();
        ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s",
                           !g_room.hosting() ? "You are in the room. Nothing to do: your game starts by itself when the host starts it."
                           : g_room.router_asked() ? "Asking your router to let the other players in ..."
                           : reach::hosting() ? (here < 2 ? "Your room is on the public list. Wait here for the players - they come in by themselves."
                                                          : (std::to_string(here) + " players are here. Start the game when everyone is in.").c_str())
                           : here < 2 ? "Your room is open. Pass on the invite code and wait here for the players."
                                      : (std::to_string(here) + " players are here. Start the game when everyone is in.").c_str());
        for (const WaitRoom::Member &member : g_room.members())
        {
            ImGui::BulletText("Cabinet %d   %s%s%s", member.cabinet, member.name.c_str(), member.cabinet == 1 ? "   (host)" : "",
                              member.cabinet == g_room.cabinet() ? "   <- you" : "");
            if (member.ping_ms < 0)
                continue;
            // der Ping zwischen dem Launcher dieses Spielers und dem des Gastgebers
            ImGui::SameLine();
            if (member.ping_ms < 80)
                ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "  ping %d ms - good", member.ping_ms);
            else if (member.ping_ms < 150)
                ImGui::TextColored(ImVec4(0.95f, 0.9f, 0.4f, 1), "  ping %d ms - playable", member.ping_ms);
            else
                ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "  ping %d ms - slow: the other cars will lag behind", member.ping_ms);
        }
        ImGui::Spacing();
        if (g_room.hosting())
        {
            if (!g_room.internet_code().empty())
            {
                ImGui::Text("Invite code:  %s", g_room.internet_code().c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy"))
                    ImGui::SetClipboardText(g_room.internet_code().c_str());
            }
            else if (g_room.router_asked())
                ImGui::TextDisabled("Invite code: asking the router ...");
            if (reach::hosting())
            {
                if (const std::string trouble = reach::trouble(); !trouble.empty())
                    ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "%s", trouble.c_str());
            }
            ImGui::TextDisabled("In the local network: %s, or \"Rooms in the local network\".", room::local_ip().c_str());
            if (!g_room.note().empty())
                ImGui::TextWrapped("%s", g_room.note().c_str());
            if (ImGui::Button("Start the game for everyone", ImVec2(260 * scale, 0)))
                g_room.start();
            help("Every launcher in the room starts the game now, yours as the host. In the game a player presses start; the others join during "
                 "the GAME JOINING PERIOD.");
            ImGui::SameLine();
        }
        else if (!g_room.note().empty())
            ImGui::TextWrapped("%s", g_room.note().c_str());
        if (ImGui::Button(g_room.hosting() ? "Close the room" : "Leave the room", ImVec2(180 * scale, 0)))
        {
            g_room.close();
            g_public.clear();
            reach::leave();
        }
    }

    bool roomTick(const td3::Settings &settings)
    {
        // die öffentlichen Räume, auf welcher Seite der Launcher auch steht
        reach::listen(settings.roomsShow, settings.roomsServer);
        if (g_room.hosting() && reach::hosting())
            reach::update(static_cast<int>(g_room.members().size()), false);
        else if (reach::hosting())
            reach::leave();
        if (!g_public.empty() && !g_room.active())
        {
            // die Leitung zum Raum steht: beitreten wie einem Raum im eigenen Netz, an diesem Ende der Leitung
            const reach::Line line = reach::line();
            std::string error;
            if (line == reach::Line::Failed)
                g_publicError = "Not joined: " + reach::reason() + ".";
            else if (line == reach::Line::Connected && !g_room.join("127.0.0.1", reach::local_port(), settings.playerName, error))
                g_publicError = "Not joined: " + error + ".";
            if (line == reach::Line::Failed || line == reach::Line::None || (line == reach::Line::Connected && !g_room.active()))
            {
                g_public.clear(); // (es ging nicht, oder den Raum gibt es nicht mehr)
                reach::leave();
            }
        }
        // Prüfhilfe: TD3_LAUNCHER_ROOM=public:<n> öffnet einen öffentlichen Raum und startet, sobald n Spieler da sind;
        // first tritt dem ersten Raum der Liste bei
        static const char *test = std::getenv("TD3_LAUNCHER_ROOM");
        static bool tested = false;
        if (test && !tested && std::strncmp(test, "public", 6) == 0)
        {
            tested = true;
            reach::Room r;
            r.game = "td3";
            r.version = std::to_string(td3::kLinkVersion);
            r.name = settings.playerName;
            r.cabinets = 4;
            std::string error;
            if (!g_room.open(settings.linkPort, "td3", settings.playerName, 4, false, error) || !reach::open(r, settings.linkPort, settings.upnp, "", error))
                room::log("launcher: the test's public room could not be opened: %s", error.c_str());
        }
        else if (test && !tested && std::strcmp(test, "first") == 0 && g_public.empty())
        {
            for (const reach::Room &r : reach::rooms())
                if (!r.playing && !r.full() && !tested)
                {
                    tested = true;
                    g_public = r.id;
                    reach::join(r.id, settings.upnp);
                }
        }
        if (test && test[6] == ':' && g_room.hosting() && !g_room.started() && static_cast<int>(g_room.members().size()) >= std::atoi(test + 7))
            g_room.start();
        if (!g_room.active())
            return false;
        g_room.poll();
        if (!g_room.active() && !g_public.empty())
        {
            g_public.clear(); // der Gastgeber hat den Raum geschlossen
            reach::leave();
        }
        if (!g_room.started())
            return false;
        // Das Spiel erbt die Umgebung: so weiß es für diesen Start, wie es verbunden wird
        SetEnvironmentVariableA("TD3_LINK", g_room.hosting() ? "host" : "join");
        SetEnvironmentVariableA("TD3_LINK_ADDRESS", g_room.hosting() ? "" : g_room.address().c_str());
        SetEnvironmentVariableA("TD3_LINK_PORT", std::to_string(g_room.port()).c_str());
        SetEnvironmentVariableA("TD3_LINK_ID", std::to_string(g_room.cabinet() ? g_room.cabinet() : 1).c_str());
        room::log("launcher: starts the game as cabinet %d of the room", g_room.cabinet());
        g_holds = reach::hosting() || !g_public.empty();
        if (reach::hosting())
            reach::update(static_cast<int>(g_room.members().size()), true); // auf der Liste: im Rennen, niemand kommt mehr herein
        g_room.close(true); // der Port im Router bleibt offen: das Spiel braucht ihn jetzt
        return true;
    }

    bool roomHoldsLine() { return g_holds; }

    void roomEnd()
    {
        reach::leave();
        reach::finish();
    }
}
