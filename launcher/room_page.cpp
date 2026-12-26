// Räume für Spieler anderswo, auf der Seite Network / Link (wie im MidV Recomp): einer öffnet einen Raum, der Launcher bittet
// den Router um den Port (UPnP) und zeigt einen Einladungscode, die anderen treten mit ihm bei (oder finden den Raum im
// lokalen Netz). Startet der Gastgeber, startet jeder Launcher sein Spiel: der Gastgeber als Gastgeber, die anderen mit
// seiner Adresse, jeder mit der Nummer aus dem Raum (TD3_LINK..., td3_host.cpp).
#include "room_page.h"

#include "td3_console_ui.h"
#include "td3_room.h"
#include "td3_waitroom.h"

#include "imgui.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace
{
    WaitRoom g_room;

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
            ImGui::TextDisabled("One opens a room and passes on its invite code; the others join; the host starts the game for all.");
            ImGui::SetNextItemWidth(300 * scale);
            if (td3::ui::InputText("Your name", name, sizeof(name)))
            {
                s.playerName = *name ? name : "Player";
                m.dirty = true;
            }
            if (ImGui::Button("Open a room", ImVec2(220 * scale, 0)))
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
            return;
        }
        // eine Zeile, was gerade ist und was zu tun bleibt
        const size_t here = g_room.members().size();
        ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s",
                           !g_room.hosting() ? "You are in the room. Nothing to do: your game starts by itself when the host starts it."
                           : g_room.router_asked() ? "Asking your router to let the other players in ..."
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
            g_room.close();
    }

    bool roomTick(const td3::Settings &)
    {
        if (!g_room.active())
            return false;
        g_room.poll();
        if (!g_room.started())
            return false;
        // Das Spiel erbt die Umgebung: so weiß es für diesen Start, wie es verbunden wird
        SetEnvironmentVariableA("TD3_LINK", g_room.hosting() ? "host" : "join");
        SetEnvironmentVariableA("TD3_LINK_ADDRESS", g_room.hosting() ? "" : g_room.address().c_str());
        SetEnvironmentVariableA("TD3_LINK_PORT", std::to_string(g_room.port()).c_str());
        SetEnvironmentVariableA("TD3_LINK_ID", std::to_string(g_room.cabinet() ? g_room.cabinet() : 1).c_str());
        room::log("launcher: starts the game as cabinet %d of the room", g_room.cabinet());
        g_room.close(true); // der Port im Router bleibt offen: das Spiel braucht ihn jetzt
        return true;
    }
}
