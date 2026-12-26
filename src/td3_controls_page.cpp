// The controls pages, from the MidV Recomp Launcher (pc/src/launcher/launcher.cpp).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "td3_controls_page.h"
#include "td3_console_ui.h"

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace td3
{

namespace {

using Cap = ControlsPage::Cap;

bool edited(ControlsPage &L, bool changed)
{
	if (changed) L.dirty = true;
	if (changed && console::on) console::play(console::Sound::Value);
	return changed;
}

void help(const char *text) { ui::Help(text); }

double now_sec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
bool escape_down() { return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0; }

// the devices anew, and the motor with them where it was running
void restart_input(ControlsPage &L)
{
	const bool motor = L.hub.ffb_active();
	L.ctl.ffb_stop();
	L.hub.shutdown();
	L.hub.init(L.window, L.s.controls.ignore_devices, false, L.s.controls.sdl_gamepads, L.s.controls.known_pads);
	if (motor) L.ctl.ffb_start(L.window);
}

void end_capture(ControlsPage &L) { L.cap = Cap::None; L.cap_action.clear(); }

// How long a key or button capture waits: then it ends by itself, binding nothing. (So that every key can be bound -
// Esc and Enter too, which the user needs: no key cancels it.) The steering and pedals wait longer and Esc cancels them.
constexpr double kCaptureSeconds = 5.0, kAxisCaptureSeconds = 15.0;

void start_capture(ControlsPage &L, Cap kind, const std::string &action, bool steer_left = true, int slot = 0)
{
	L.cap = kind;
	L.cap_action = action;
	L.cap_slot = slot;
	L.cap_steer_left = steer_left;
	L.cap_started = now_sec();
	L.ctl.begin_capture();
	L.cap_live = 0;
	if (kind == Cap::Key) L.ctl.poll_capture_key();     // arm the edge detector
}

// The analog binding an axis capture fills: "steer", "accel" or "brake"
AxisBinding &axis_target(ControlsPage &L, const std::string &action)
{
	ControlSettings &c = L.s.controls;
	return action == "steer" ? c.steer : action == "accel" ? c.accel : c.brake;
}

void capture_popup(ControlsPage &L)
{
	if (L.cap == Cap::None) return;
	ImGui::OpenPopup("Bind input");
	ImVec2 c = ImGui::GetMainViewport()->GetCenter();
	ImGui::SetNextWindowPos(c, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(520 * L.scale, 0));
	// (no navigation inside: Enter, Space or the pad's accept are what is being bound, not a press of "Cancel")
	if (!ImGui::BeginPopupModal("Bind input", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav)) return;

	ImGui::PushTextWrapPos(0.0f);
	bool analog = L.cap == Cap::Axis;
	const char *what = L.cap_action.c_str();
	if (analog)
	{
		if (L.cap_action == "steer") ImGui::TextWrapped("Turn the wheel (or move the stick) all the way to the %s.", L.cap_steer_left ? "LEFT" : "RIGHT");
		else if (L.cap_action == "accel") ImGui::TextWrapped("Press the ACCELERATOR pedal (or trigger) fully.");
		else ImGui::TextWrapped("Press the BRAKE pedal (or trigger) fully.");
		ImGui::TextDisabled("Every attached controller is listened to. The first axis that moves clearly is bound; its direction is learnt.");
	}
	else if (L.cap == Cap::Key)
		ImGui::Text("Press the key for \"%s\".", what);
	else
		ImGui::Text("Press a button (or hat direction) on any controller for \"%s\".", what);
	const double limit = analog ? kAxisCaptureSeconds : kCaptureSeconds, left = limit - (now_sec() - L.cap_started);
	if (L.cap == Cap::Key)
		ImGui::TextDisabled("Any key, Esc and Enter too. Nothing pressed for %.0f s: nothing changes (%.0f).", limit, std::ceil(std::max(0.0, left)));
	else
		ImGui::TextDisabled(analog ? "Esc or B on a gamepad cancels; nothing within %.0f s, too (%.0f)." : "Esc cancels; nothing within %.0f s, too (%.0f).", limit, std::ceil(std::max(0.0, left)));
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	ImGui::ProgressBar(std::clamp(float((now_sec() - L.cap_started) / limit), 0.0f, 1.0f), ImVec2(-1, 6), "");
	bool done = ImGui::Button("Cancel", ImVec2(120 * L.scale, 0));   // (the mouse; the popup takes no keys or pad buttons for itself)

	// a key or button into the action's list: replaces the one clicked (cap_slot), or comes after the others ("+");
	// a list that has it already keeps it once
	auto put = [&](std::string &list, const std::string &one) {
		std::vector<std::string> v = split_bindings(list);
		if (L.cap_slot >= 0 && L.cap_slot < int(v.size())) v[size_t(L.cap_slot)] = one;
		else v.push_back(one);
		std::vector<std::string> u;
		for (const std::string &x : v) if (std::find(u.begin(), u.end(), x) == u.end()) u.push_back(x);
		list = join_bindings(u);
	};
	if (done) {}
	else if (L.cap != Cap::Key && escape_down()) done = true;
	else if (analog && L.ctl.menu_nav(false).back) done = true;
	else if (L.cap == Cap::Key && now_sec() - L.cap_started > 0.25)
	{
		std::string k = L.ctl.poll_capture_key();
		if (!k.empty())
		{
			std::string &list = L.s.controls.key[L.cap_action];
			if (split_bindings(list).empty()) list.clear();   // ("NONE")
			put(list, k);
			L.dirty = true; done = true;
		}
	}
	else if (L.cap == Cap::Pad && now_sec() - L.cap_started > 0.25)
	{
		std::string b, label;
		if (L.ctl.poll_capture_button(b, label))
		{
			// a controller button belongs to one action only: take it away from the previous owner
			for (auto &kv : L.s.controls.pad)
				if (kv.first != L.cap_action)
				{
					std::vector<std::string> v = split_bindings(kv.second);
					const size_t n = v.size();
					v.erase(std::remove(v.begin(), v.end(), b), v.end());
					if (v.size() != n) kv.second = join_bindings(v);
				}
			put(L.s.controls.pad[L.cap_action], b);
			L.dirty = true;
			done = true;
		}
	}
	else if (analog)
	{
		AxisRole role = L.cap_action == "steer" ? AxisRole::Steer : (L.cap_action == "accel" ? AxisRole::Accel : AxisRole::Brake);
		AxisBinding ab;
		if (L.ctl.poll_capture_axis(role, L.cap_steer_left, ab, L.cap_live))
		{
			axis_target(L, L.cap_action) = ab;
			L.dirty = true;
			done = true;
		}
	}
	if (left <= 0) done = true;
	if (done) { ImGui::CloseCurrentPopup(); end_capture(L); }
	ImGui::EndPopup();
}

// A small square button with a drawn sign (the font has no such glyphs): a bin (clears a binding) or a plus (one more
// binding). Works with the mouse, the keys and the pad like any button; the tooltip says what it does.
enum class Icon { Bin, Plus };
bool icon_button(const char *id, Icon icon, const char *tip)
{
	const float h = ImGui::GetFrameHeight();
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const bool pressed = ImGui::InvisibleButton(id, ImVec2(h, h));
	const bool hot = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
	ImDrawList *d = ImGui::GetWindowDrawList();
	d->AddRectFilled(p, ImVec2(p.x + h, p.y + h), ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : hot ? ImGuiCol_ButtonHovered : ImGuiCol_Button), ImGui::GetStyle().FrameRounding);
	const ImU32 c = ImGui::GetColorU32(ImGuiCol_Text);
	const float u = h / 16.0f, t = std::max(1.0f, 1.4f * u);
	if (icon == Icon::Plus)
	{
		d->AddLine(ImVec2(p.x + 8 * u, p.y + 4 * u), ImVec2(p.x + 8 * u, p.y + 12 * u), c, t * 1.2f);
		d->AddLine(ImVec2(p.x + 4 * u, p.y + 8 * u), ImVec2(p.x + 12 * u, p.y + 8 * u), c, t * 1.2f);
	}
	else
	{
		// lid with its handle, then the can, narrower at the bottom, with two grooves
		d->AddLine(ImVec2(p.x + 3.5f * u, p.y + 4.5f * u), ImVec2(p.x + 12.5f * u, p.y + 4.5f * u), c, t);
		d->AddRect(ImVec2(p.x + 6.5f * u, p.y + 2.5f * u), ImVec2(p.x + 9.5f * u, p.y + 4.5f * u), c, 0, 0, t * 0.8f);
		const ImVec2 can[4] = {ImVec2(p.x + 4.5f * u, p.y + 6 * u), ImVec2(p.x + 11.5f * u, p.y + 6 * u), ImVec2(p.x + 10.8f * u, p.y + 13.5f * u), ImVec2(p.x + 5.2f * u, p.y + 13.5f * u)};
		d->AddPolyline(can, 4, c, ImDrawFlags_Closed, t);
		d->AddLine(ImVec2(p.x + 7 * u, p.y + 7.5f * u), ImVec2(p.x + 7.1f * u, p.y + 12 * u), c, t * 0.7f);
		d->AddLine(ImVec2(p.x + 9 * u, p.y + 7.5f * u), ImVec2(p.x + 8.9f * u, p.y + 12 * u), c, t * 0.7f);
	}
	if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("%s", tip);
	return pressed;
}

void controls_devices(ControlsPage &L)
{
	ImGui::TextWrapped("Every attached controller is read at once, alongside the keyboard. A wheel base that Windows lists as two "
	                   "devices (Fanatec: one steers, the other carries what is plugged into the wheel) is shown with both, told apart by "
	                   "their axis and button counts. Bind the steering by turning the wheel: the device that moves is taken, and the "
	                   "motor is found on whichever of the two has it.");
	if (ui::Button("Refresh devices")) restart_input(L);
	ImGui::SetNextItemWidth(260 * L.scale);
	if (edited(L, ui::InputText("Ignore (names, comma separated)", L.ignore_buf, sizeof(L.ignore_buf)))) L.s.controls.ignore_devices = L.ignore_buf;
	ui::SameLine();
	if (ui::Button("Apply")) restart_input(L);
	if (edited(L, ui::Checkbox("Read Switch, PlayStation and other pads through SDL3", &L.s.controls.sdl_gamepads)))
		restart_input(L);
	help("SDL3 reads the Switch Pro Controller, Joy-Cons, DualShock 4, DualSense, 8BitDo and other pads that Windows reads badly "
	     "or without rumble, as Xbox pads with rumble. Xbox pads stay with XInput and wheels with DirectInput. Off: those pads "
	     "through DirectInput, as before.");
	ui::SameLine();
	{
		const std::string s = L.hub.sdl_status();
		if (L.s.controls.sdl_gamepads && s.rfind("SDL3 ", 0) != 0) ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "(%s)", s.c_str());
		else ImGui::TextDisabled("(%s)", s.c_str());
	}
	if (edited(L, ui::Checkbox("Lay out known pads as Xbox pads", &L.s.controls.known_pads)))
		restart_input(L);
	help("A pad Windows reads as a plain joystick (Logitech, Thrustmaster, 8BitDo and others in their DirectInput mode) is "
	     "looked up in SDL's list of known pads - about 300 in SDL3.dll, more with the community's gamecontrollerdb.txt put "
	     "beside the program - and laid out as an Xbox pad: its stick steers and its buttons are the right ones with nothing "
	     "bound. Needs SDL3. Off: such a pad under its own axis and button numbers, as before (bindings made then need that).");

	if (console::on)
		for (int i = 0; i < L.hub.count(); i++)
		{
			const DeviceInfo &d = L.hub.info(i);
			ImGui::PushID(i);
			const std::string what = std::string(d.backend == Backend::XInput ? "XInput" : d.backend == Backend::SDL ? "SDL3" : "DirectInput") + (d.xbox_layout ? ", Xbox pad" : "") +
			                         (!d.ffb ? "" : d.backend == Backend::DInput ? ", force feedback" : ", rumble");
			if (console::row(d.name.c_str(), what.c_str(), L.selected_device == i)) L.selected_device = i;
			ImGui::PopID();
		}
	else if (ImGui::BeginTable("devs", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Device", 0, 3.0f);
		ImGui::TableSetupColumn("API");
		ImGui::TableSetupColumn("Axes");
		ImGui::TableSetupColumn("Buttons");
		ImGui::TableSetupColumn("Motor");
		ImGui::TableSetupColumn("Part of");
		ImGui::TableHeadersRow();
		for (int i = 0; i < L.hub.count(); i++)
		{
			const DeviceInfo &d = L.hub.info(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::Selectable(d.name.c_str(), L.selected_device == i, ImGuiSelectableFlags_SpanAllColumns)) L.selected_device = i;
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.backend == Backend::XInput ? "XInput" : d.backend == Backend::SDL ? "SDL3, read as an Xbox pad" : d.xbox_layout ? "DirectInput, read as an Xbox pad" : "DirectInput");
			ImGui::TableNextColumn(); ImGui::Text("%zu", d.axes.size());
			ImGui::TableNextColumn(); ImGui::Text("%d%s", d.buttons, d.hat ? " + hat" : "");
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.ffb ? (d.backend == Backend::DInput ? "force feedback" : "rumble") : "-");
			ImGui::TableNextColumn(); if (d.siblings) ImGui::Text("%s (%d devices)", d.base.c_str(), d.siblings + 1); else ImGui::TextDisabled("-");
		}
		ImGui::EndTable();
	}
	if (L.hub.count() == 0) ImGui::TextDisabled("No controller found. The keyboard always works.");

	const DeviceState *st = L.ctl.device_state(L.selected_device);
	if (st && L.selected_device < L.hub.count())
	{
		const DeviceInfo &d = L.hub.info(L.selected_device);
		ui::SeparatorText("Live input");
		for (size_t a = 0; a < d.axes.size() && a < st->axis.size(); a++)
		{
			char lbl[32];
			std::snprintf(lbl, sizeof(lbl), "%s %+.2f", d.axes[a].c_str(), st->axis[a]);
			ImGui::ProgressBar((st->axis[a] + 1.0f) * 0.5f, ImVec2(260 * L.scale, 0), lbl);
		}
		std::string pressed;
		for (size_t b = 0; b < st->button.size(); b++) if (st->button[b]) pressed += std::to_string(b + 1) + " ";
		ImGui::Text("Buttons down: %s", pressed.empty() ? "-" : pressed.c_str());
	}
}

// (the game's menu) an analog control's line: what it is bound to; accept opens what can be done with it
void axis_line(ControlsPage &L, const char *action, const char *label, const std::string &text)
{
	AxisBinding &b = axis_target(L, action);
	if (!console::list(label, text.c_str())) return;
	if (ImGui::Selectable("Bind: move it when asked")) start_capture(L, Cap::Axis, action, true);
	if (b.bound() && ImGui::Selectable("Clear: every device's default")) { b = AxisBinding{}; L.dirty = true; }
	ui::EndCombo();
}

// (the game's menu) the bindings, a line for each action with its buttons and keys; accept opens what can be done with them
void bindings_lines(ControlsPage &L)
{
	ControlSettings &c = L.s.controls;
	ui::SeparatorText("Wheel, pedals and sticks");
	ImGui::PushID("axes");   // (an action below may have the same name)
	axis_line(L, "steer", "Steering", L.ctl.axis_label(c.steer));
	axis_line(L, "accel", "Accelerator", L.ctl.axis_label(c.accel));
	axis_line(L, "brake", "Brake", L.ctl.axis_label(c.brake));
	ImGui::PopID();
	const char *group = "";
	for (const ActionInfo &a : action_table())
	{
		if (std::string(a.group) != group) { group = a.group; ui::SeparatorText(group); }
		std::string &pads = c.pad[a.id], &keys = c.key[a.id];
		std::vector<std::string> pad = split_bindings(pads), key = split_bindings(keys);
		key.erase(std::remove(key.begin(), key.end(), "NONE"), key.end());
		std::string text;
		for (const std::string &one : pad) text += (text.empty() ? "" : ", ") + L.ctl.pad_label(one);
		for (const std::string &one : key) text += (text.empty() ? "" : ", ") + key_display_name(one);
		if (!console::list(a.label, text.empty() ? "-" : text.c_str())) continue;
		if (ImGui::Selectable(pad.empty() ? "Bind a button" : "Bind one more button")) start_capture(L, Cap::Pad, a.id, true, -1);
		if (ImGui::Selectable(key.empty() ? "Bind a key" : "Bind one more key")) start_capture(L, Cap::Key, a.id, true, -1);
		for (size_t i = 0; i < pad.size(); i++)
			if (ImGui::Selectable(("Remove " + L.ctl.pad_label(pad[i]) + "##b" + std::to_string(i)).c_str())) { pad.erase(pad.begin() + i); pads = join_bindings(pad); L.dirty = true; break; }
		for (size_t i = 0; i < key.size(); i++)
			if (ImGui::Selectable(("Remove " + key_display_name(key[i]) + "##k" + std::to_string(i)).c_str())) { key.erase(key.begin() + i); keys = key.empty() ? std::string("NONE") : join_bindings(key); L.dirty = true; break; }
		ui::EndCombo();
	}
}

void controls_bindings(ControlsPage &L)
{
	ControlSettings &c = L.s.controls;
	if (console::on) bindings_lines(L);
	else
	{
	{
	ui::SeparatorText("Wheel, pedals and sticks");
	ImGui::TextWrapped("Move the control when asked: the axis and its direction are learnt. A pedal also learns whether it rests at one end "
	                   "of its axis or at the centre (a combined-pedal axis, where it covers one half). Unbound controls fall back to every "
	                   "device's default.");
	struct Row { const char *id, *label; AxisBinding *b; float live; };
	Row rows[] = {{"steer", "Steering", &c.steer, L.ctl.steer_value()}, {"accel", "Accelerator", &c.accel, L.ctl.accel_value() * 2 - 1},
	              {"brake", "Brake", &c.brake, L.ctl.brake_value() * 2 - 1}};
	for (Row &r : rows)
	{
		ImGui::PushID(r.id);
		ImGui::Text("%-12s", r.label);
		ImGui::SameLine(120 * L.scale);
		if (ImGui::Button((L.ctl.axis_label(*r.b) + "##a").c_str(), ImVec2(420 * L.scale, 0)))
		{
			bool left = true;
			start_capture(L, Cap::Axis, r.id, left);
		}
		ImGui::SameLine();
		if (icon_button("##clear", Icon::Bin, "Clear: every device's default")) { *r.b = AxisBinding{}; L.dirty = true; }
		ImGui::SameLine();
		ImGui::ProgressBar((r.live + 1.0f) * 0.5f, ImVec2(140 * L.scale, 0), "");
		ImGui::PopID();
	}
	}

	ImGui::SeparatorText("Keys and buttons");
	ImGui::TextWrapped("Bind a keyboard key and/or a controller button per action. Controller buttons are tied to the device that "
	                   "pressed them (name + button), so a button on the wheel and the same number on a shifter never mix.");
	const char *group = "";
	if (ImGui::BeginTable("bind", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Action", 0, 2.0f);
		ImGui::TableSetupColumn("Keyboard", 0, 2.0f);
		ImGui::TableSetupColumn("Controller", 0, 3.0f);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 10.0f);
		ImGui::TableHeadersRow();
		for (const ActionInfo &a : action_table())
		{
			if (std::string(a.group) != group)
			{
				group = a.group;
				ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", a.group);
			}
			ImGui::PushID(a.id);
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextUnformatted(a.label);
			// each binding its own box (a click binds it anew), then "+" (one more) on the last line and a bin (clears that one)
			auto cell = [&](bool keys, float width) {
				std::string &list = keys ? c.key[a.id] : c.pad[a.id];
				std::vector<std::string> v = split_bindings(list);
				const int n = std::max(1, int(v.size()));
				const Cap kind = keys ? Cap::Key : Cap::Pad;
				for (int i = 0; i < n; i++)
				{
					ImGui::PushID(i + (keys ? 0 : 1000));
					const std::string one = i < int(v.size()) ? v[size_t(i)] : std::string();
					const std::string text = keys ? key_display_name(one.empty() ? "NONE" : one) : L.ctl.pad_label(one);
					if (ImGui::Button((text + "##b").c_str(), ImVec2(width, 0))) start_capture(L, kind, a.id, true, i);
					ImGui::SameLine(0, 4);
					if (i == n - 1) { if (icon_button("##add", Icon::Plus, keys ? "One more key for this action" : "One more button for this action")) start_capture(L, kind, a.id, true, -1); }
					else ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
					ImGui::SameLine(0, 4);
					ImGui::BeginDisabled(one.empty());
					if (icon_button("##del", Icon::Bin, "Remove this binding"))
					{
						v.erase(v.begin() + i);
						list = keys && v.empty() ? std::string("NONE") : join_bindings(v);
						L.dirty = true;
					}
					ImGui::EndDisabled();
					if (keys && !one.empty() && mame_key_to_vk(one))
					{
						// a key shared with another action (MAME itself shares Ctrl and Alt) is flagged, not refused
						for (const ActionInfo &o : action_table())
						{
							if (std::string(o.id) == a.id) continue;
							const std::vector<std::string> ov = split_bindings(c.key[o.id]);
							if (std::find(ov.begin(), ov.end(), one) == ov.end()) continue;
							ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "also: %s", o.label);
							break;
						}
					}
					if (!keys && !one.empty())
					{
						size_t bar = one.rfind('|');
						std::string dev = bar == std::string::npos ? std::string() : one.substr(0, bar);
						while (!dev.empty() && (dev.back() == ' ' || dev.back() == '\t')) dev.pop_back();
						if (dev.empty() || !L.ctl.binding_device_present(dev)) { ImGui::SameLine(); ImGui::TextDisabled("(not attached)"); }
					}
					ImGui::PopID();
				}
			};
			ImGui::TableNextColumn();
			cell(true, 130 * L.scale);
			ImGui::TableNextColumn();
			cell(false, 230 * L.scale);
			ImGui::TableNextColumn();
			if (L.ctl.action_active(a.id)) ImGui::TextColored(ImVec4(0.3f, 1, 0.3f, 1), "*");
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	}
	ImGui::Spacing();
	if (ui::Button("Reset keyboard + buttons to defaults"))
	{
		default_bindings(c);
		L.dirty = true;
	}
	help("An Xbox pad (PlayStation and Switch pads alike): left stick steers, RT accelerates, LT brakes, RB / LB shift up / down, "
	     "Back coin, Start start, Y the seat belt, Home the menu. Steering and pedals stay as they are: while a wheel or pedals are "
	     "bound and attached they drive, otherwise the pad's stick and triggers.");
}

// ---- Controls > Analog: steering, accelerator and brake, each with its source, its settings and a graph of its response
// with the input on it live


// A response graph: the input across (centred: -1..1, else 0..1), the answer up (to +-top); the input marked when live.
void response_graph(const char *id, bool centred, float top, const std::function<float(float)> &f, bool live_on, float live_x,
                    const char *ylabel, const char *xl, const char *xr, const char *empty)
{
	const float k0 = ImGui::GetFontSize() / 16.0f;
	const ImVec2 sz(300 * k0, (centred ? 170 : 130) * k0);
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton(id, sz);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float x0 = p0.x + 2, y0 = p0.y + 2, w = sz.x - 4, h = sz.y - 22 * k0;
	const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border), text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	const ImU32 curve = ImGui::GetColorU32(ImGuiCol_PlotLines), live = ImGui::GetColorU32(ImGuiCol_PlotLinesHovered);
	const float lo = centred ? -1.0f : 0.0f;
	auto pt = [&](float x, float y) {
		const float ys = centred ? (std::clamp(y, -top, top) / top + 1.0f) * 0.5f : std::clamp(y, 0.0f, top) / top;
		return ImVec2(x0 + (x - lo) / (1.0f - lo) * w, y0 + h - ys * h);
	};
	dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), ImGui::GetColorU32(ImGuiCol_FrameBg));
	for (int k = 1; k < 4; k++)
	{
		const float t = centred && k == 2 ? 2.0f : 1.0f;
		dl->AddLine(ImVec2(x0 + w * k / 4, y0), ImVec2(x0 + w * k / 4, y0 + h), grid, t);
		dl->AddLine(ImVec2(x0, y0 + h * k / 4), ImVec2(x0 + w, y0 + h * k / 4), grid, t);
	}
	if (top > 1.0f)
	{   // the full answer at 100 %
		dl->AddLine(pt(lo, 1), pt(1, 1), text);
		if (centred) dl->AddLine(pt(lo, -1), pt(1, -1), text);
	}
	dl->AddLine(pt(lo, lo), pt(1, 1), text);    // straight, for comparison
	ImVec2 prev = pt(lo, f(lo));
	for (int k = 1; k <= 128; k++)
	{
		const float x = lo + (1.0f - lo) * float(k) / 128.0f;
		const ImVec2 q = pt(x, f(x));
		dl->AddLine(prev, q, curve, 2.5f);
		prev = q;
	}
	if (live_on)
	{
		dl->AddLine(ImVec2(pt(live_x, 0).x, y0), ImVec2(pt(live_x, 0).x, y0 + h), live);
		dl->AddCircleFilled(pt(live_x, f(live_x)), 6.0f, live);
	}
	dl->AddText(ImVec2(x0 + 4, y0 + 2), text, ylabel);
	if (!live_on) dl->AddText(ImVec2(x0 + 4, y0 + 18 * k0), text, empty);
	dl->AddText(ImVec2(x0, y0 + h + 3), text, xl);
	dl->AddText(ImVec2(x0 + w - ImGui::CalcTextSize(xr).x, y0 + h + 3), text, xr);
}

// A bar with what goes to the game (centred: -1..1, else 0..1), with a text in its middle.
void response_bar(float v, bool centred, const char *l, const char *mid, const char *r)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 b0 = ImGui::GetCursorScreenPos();
	const float k0 = ImGui::GetFontSize() / 16.0f, bh = 16 * k0, bx0 = b0.x + 2, bw = 296 * k0, base = centred ? bx0 + bw * 0.5f : bx0;
	const float vx = centred ? base + std::clamp(v, -1.0f, 1.0f) * bw * 0.5f : bx0 + std::clamp(v, 0.0f, 1.0f) * bw;
	const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	ImGui::Dummy(ImVec2(300 * k0, bh + 20 * k0));
	dl->AddRectFilled(ImVec2(bx0, b0.y), ImVec2(bx0 + bw, b0.y + bh), ImGui::GetColorU32(ImGuiCol_FrameBg));
	dl->AddRectFilled(ImVec2(std::min(base, vx), b0.y + 2), ImVec2(std::max(base, vx), b0.y + bh - 2), ImGui::GetColorU32(ImGuiCol_PlotHistogram));
	if (centred) dl->AddLine(ImVec2(base, b0.y), ImVec2(base, b0.y + bh), ImGui::GetColorU32(ImGuiCol_Border), 2.0f);
	dl->AddLine(ImVec2(vx, b0.y - 2), ImVec2(vx, b0.y + bh + 2), ImGui::GetColorU32(ImGuiCol_PlotLinesHovered), 3.0f);
	dl->AddText(ImVec2(bx0, b0.y + bh + 2), text, l);
	dl->AddText(ImVec2(bx0 + bw * 0.5f - ImGui::CalcTextSize(mid).x * 0.5f, b0.y + bh + 2), text, mid);
	dl->AddText(ImVec2(bx0 + bw - ImGui::CalcTextSize(r).x, b0.y + bh + 2), text, r);
}

// The source line of an analog control: its axis, with the buttons to bind it (as on Bindings) or clear it; nothing
// bound, an Xbox pad's default ('fallback').
void analog_source(ControlsPage &L, const char *action, const std::string &fallback, bool live)
{
	if (console::on)
	{
		const AxisBinding &a = axis_target(L, action);
		ImGui::PushID(action);
		axis_line(L, action, "Source", a.bound() ? L.ctl.axis_label(a) + (L.ctl.binding_device_present(a.device) ? "" : " - not connected")
		                                         : live ? fallback.substr(0, fallback.find(" (")) : std::string("none (keyboard only)"));
		ImGui::PopID();
		return;
	}
	ImGui::PushID(action);
	AxisBinding &b = axis_target(L, action);
	ImGui::TextDisabled("Source:");
	ui::SameLine();
	if (b.bound())
		ImGui::Text("%s%s", L.ctl.axis_label(b).c_str(), L.ctl.binding_device_present(b.device) ? "" : "  - not connected");
	else ImGui::Text("%s", live ? fallback.c_str() : "none (keyboard only)");
	ui::SameLine();
	if (ImGui::SmallButton("Bind...")) start_capture(L, Cap::Axis, action, true);
	if (b.bound())
	{
		ui::SameLine();
		if (ImGui::SmallButton("Clear")) { b = AxisBinding{}; L.dirty = true; }
	}
	ImGui::PopID();
}

const float kGraphColumn = 32.0f;   // where the graphs stand, in font heights: one place in every section

void analog_steering(ControlsPage &L)
{
	ControlSettings &c = L.s.controls;
	ui::SeparatorText("Steering");
	const int src = L.ctl.steer_source();
	analog_source(L, "steer", "Xbox / PlayStation pad, left stick (the default with nothing bound)", src == kSteerPadStick);
	// what the graph shows: the source in use, else what is bound (a wheel is known only once it is connected)
	const int shown = src != kSteerNone ? src : c.steer.bound() ? kSteerStick : kSteerPadStick;
	const bool stick = shown != kSteerWheel, rel = stick && c.stick_mode == 1;

	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Deadzone", &c.steer_deadzone, 0, 30, "%d%%"));
	help("Around the centre, nothing steers up to this share of the travel (a bound wheel or stick; the unbound Xbox stick has its own 12 %).");
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Range (full lock at)", &c.steer_range, 20, 200, "%d%%"));
	help("The share of the travel that gives full lock. Lower it if the wheel base turns further than you want to use.");
	ImGui::Spacing();
	ImGui::TextDisabled("Controller stick only (a wheel steers 1:1):");
	static const char *const modes[] = {"Direct: the stick's position is the wheel's", "Relative: the stick turns the wheel"};
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::Combo("Stick steering", &c.stick_mode, modes, 2));
	help("For a controller's stick only: a wheel (a driving device to Windows) always steers 1:1.\n\n"
	     "Direct: push the stick halfway, the wheel turns halfway; let go, it is straight again.\n"
	     "Relative: the stick turns the wheel, the further the faster; let go, the wheel stays where it is (or goes back "
	     "at 'Return to centre'). A long bend is one push and let go instead of holding the stick at one angle.");
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Sensitivity", &c.stick_sensitivity, 10, 300, "%d%%"));
	help(c.stick_mode == 1 ? "How fast the wheel turns. 100 %: a full push turns it from straight to full lock in about a quarter second."
	                       : "How far the wheel turns for a push. 100 %: a full push is full lock; above, full lock comes before the stick's end; "
	                         "below, the stick never reaches full lock.");
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Linearity", &c.stick_linearity, 0, 100, "%d%%"));
	help("100 %: the response grows straight with the push. Lower: small pushes do much less (finer steering on the straight), "
	     "the full push still does the full amount.");
	if (c.stick_mode == 0)
	{
		ImGui::SetNextItemWidth(260 * L.scale);
		edited(L, ui::SliderInt("Smoothing", &c.stick_smoothing, 0, 300, "%d ms"));
		help("The wheel follows the stick at a limited speed: the time from straight to full lock at a full push. Back towards "
		     "the centre it is twice as fast. 0: the wheel jumps with the stick, every twitch of the thumb is the wheel's.");
	}
	if (c.stick_mode == 1)
	{
		ImGui::SetNextItemWidth(260 * L.scale);
		edited(L, ui::SliderInt("Return to centre", &c.stick_return, 0, 300, "%d%%"));
		help("With the stick let go: 0 % - the wheel stays where it is; 100 % - it goes back as fast as a full push turns it.");
	}
	if (ui::Button("Defaults: Gamepad##steer"))
	{
		c.steer_deadzone = 3; c.steer_range = 100;
		c.stick_mode = 0; c.stick_sensitivity = 100; c.stick_return = 0;
		c.stick_linearity = ControlSettings::kStickLinearity; c.stick_smoothing = ControlSettings::kStickSmoothing;
		L.dirty = true;
	}
	help("The stick preset for gamepads: finer near the centre, the wheel follows the stick in 70 ms. A wheel is not touched.");
	ui::SameLine();
	if (ui::Button("Linear##steer"))
	{
		c.stick_mode = 0; c.stick_sensitivity = 100; c.stick_return = 0; c.stick_linearity = 100; c.stick_smoothing = 0;
		L.dirty = true;
	}
	help("The stick's position is the wheel's, straight and at once.");
	ImGui::EndGroup();

	if (!console::on) ImGui::SameLine(ImGui::GetFontSize() * kGraphColumn);
	ImGui::BeginGroup();
	const bool on = src != kSteerNone;
	const float raw = on ? L.ctl.steer_raw() : 0.0f;
	const float top = rel ? std::max(1.0f, float(c.stick_sensitivity) / 100.0f) : 1.0f;
	response_graph("steer_graph", true, top, [&](float x) { return steer_response(x, shown, c); }, on, raw,
	               rel ? "turning speed" : "wheel", "left", "right", "(nothing analog steers)");
	// the wheel: where it stands. Relative: worked out here from the stick (the launcher's own frames), so the bar shows it
	// turning while the stick is held and staying (or going back) when let go - in the game's menu as well, where the
	// game's wheel holds still.
	static float wheel = 0.0f;
	const float frames = std::min(ImGui::GetIO().DeltaTime, 0.1f) * 60.0f;
	if (!rel) wheel = stick ? stick_follow(wheel, steer_response(raw, shown, c), c.stick_smoothing, frames) : steer_response(raw, shown, c);
	else
	{
		const float speed = steer_response(raw, shown, c);
		if (speed != 0) wheel += speed * kStickTurnRate * frames;
		else
		{
			const float back = float(c.stick_return) / 100.0f * kStickTurnRate * frames;
			wheel = wheel > 0 ? std::max(0.0f, wheel - back) : std::min(0.0f, wheel + back);
		}
		wheel = std::clamp(wheel, -1.0f, 1.0f);
	}
	char wl[48];
	std::snprintf(wl, sizeof(wl), "wheel: %+d %%", int(std::lround(wheel * 100.0f)));
	response_bar(wheel, true, "full left", wl, "full right");
	ImGui::EndGroup();
}

void analog_pedal(ControlsPage &L, const char *action, const char *title, AxisBinding &b, int &dz, int &full, int &lin,
                  bool analog, float raw, const char *trigger)
{
	ui::SeparatorText(title);
	analog_source(L, action, std::string("Xbox / PlayStation pad, ") + trigger + " (the default with nothing bound)", analog && !b.bound());
	ImGui::PushID(action);
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Deadzone (starts at)", &dz, 0, 50, "%d%%"));
	help("Nothing happens up to this share of the travel: a pedal or trigger that does not rest exactly at zero.");
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Full at", &full, 50, 100, "%d%%"));
	help("From this share of the travel on it is fully pressed: a pedal or trigger that does not reach its end, or for less travel.");
	ImGui::SetNextItemWidth(260 * L.scale);
	edited(L, ui::SliderInt("Linearity", &lin, 0, 100, "%d%%"));
	help("100 %: the answer grows straight with the travel. Lower: the first part of the travel does less (finer at the start), "
	     "the full press still does the full amount.");
	if (ui::Button("Defaults")) { dz = 2; full = 100; lin = 100; L.dirty = true; }
	ImGui::EndGroup();
	if (!console::on) ImGui::SameLine(ImGui::GetFontSize() * kGraphColumn);
	ImGui::BeginGroup();
	const int d = dz, fu = full, li = lin;
	response_graph("graph", false, 1.0f, [=](float x) { return pedal_response(x, d, fu, li); }, analog, raw, title, "released", "pressed",
	               "(no pedal or trigger)");
	const float out = analog ? pedal_response(raw, dz, full, lin) : 0.0f;
	char ol[48];
	std::snprintf(ol, sizeof(ol), "to the game: %d %%", int(std::lround(out * 100.0f)));
	response_bar(out, false, "", ol, "");
	ImGui::EndGroup();
	ImGui::PopID();
}

void controls_analog(ControlsPage &L)
{
	ControlSettings &c = L.s.controls;
	L.analog_shown = true;
	analog_steering(L);
	analog_pedal(L, "accel", "Accelerator", c.accel, c.accel_deadzone, c.accel_full, c.accel_linearity, L.ctl.accel_analog(), L.ctl.accel_raw(), "right trigger");
	analog_pedal(L, "brake", "Brake", c.brake, c.brake_deadzone, c.brake_full, c.brake_linearity, L.ctl.brake_analog(), L.ctl.brake_raw(), "left trigger");
	ui::SeparatorText("Keyboard");
	ImGui::TextWrapped("Keyboard steering and pedals use MAME's analog-input model: each frame a held key adds 'key delta' to an accumulator, "
	                   "the reported value is the accumulator times 'sensitivity', and a released key returns by 'centre delta' per frame. "
	                   "");
	struct Item { const char *label; AnalogKeys *k; };
	Item items[] = {{"Steering", &c.steer_keys}, {"Accelerator", &c.accel_keys}, {"Brake", &c.brake_keys}};
	for (Item &it : items)
	{
		ImGui::PushID(it.label);
		ui::SeparatorText(it.label);
		ImGui::SetNextItemWidth(260 * L.scale);
		edited(L, ui::SliderInt("Sensitivity", &it.k->sensitivity, 1, 400, "%d%%"));
		ImGui::SetNextItemWidth(260 * L.scale);
		edited(L, ui::SliderInt("Key delta", &it.k->key_delta, 1, 200));
		ImGui::SetNextItemWidth(260 * L.scale);
		edited(L, ui::SliderInt("Centre delta", &it.k->center_delta, 0, 200));
		ImGui::PopID();
	}
	if (ui::Button("Defaults##keys"))
	{
		{ const ControlSettings d; c.steer_keys = d.steer_keys; c.accel_keys = d.accel_keys; c.brake_keys = d.brake_keys; }
		L.dirty = true;
	}
	edited(L, ui::Checkbox("Read keyboard and controllers when the window is in the background", &c.background_input));
	ui::SeparatorText("Monitor (what goes to the game, the keyboard included)");
	ImGui::ProgressBar((L.ctl.steer_value() + 1) * 0.5f, ImVec2(300 * L.scale, 0), "steer");
	ImGui::ProgressBar(L.ctl.accel_value(), ImVec2(300 * L.scale, 0), "accelerator");
	ImGui::ProgressBar(L.ctl.brake_value(), ImVec2(300 * L.scale, 0), "brake");
}

void controls_ffb(ControlsPage &L)
{
	FfbSettings &f = L.s.ffb;
	ImGui::TextWrapped("The original's force: the game centres the wheel with a force that grows with the steering, and shakes it in crashes, "
	                   "hits and on rough ground. It goes to the wheel's motor through DirectInput; the axis is taken from the steering binding.");
	edited(L, ui::Checkbox("Force feedback", &f.enabled));
	std::string cur = f.device.empty() ? "Auto (steering device, else first wheel with a motor)" : f.device;
	if (ui::BeginCombo("Device", cur.c_str()))
	{
		if (ImGui::Selectable("Auto (steering device, else first wheel with a motor)", f.device.empty())) { f.device.clear(); L.dirty = true; }
		for (int i = 0; i < L.hub.count(); i++)
			if (L.hub.info(i).backend == Backend::DInput && L.hub.info(i).ffb)
				if (ImGui::Selectable(L.hub.info(i).name.c_str(), f.device == L.hub.info(i).name)) { f.device = L.hub.info(i).name; L.dirty = true; }
		ui::EndCombo();
	}
	int tgt = L.ctl.ffb_target_device();
	ImGui::TextDisabled("Will use: %s", tgt >= 0 ? L.hub.info(tgt).name.c_str() : "no wheel with a motor found");
	ImGui::SetNextItemWidth(300 * L.scale);
	edited(L, ui::SliderInt("Strength", &f.strength, 0, 300, "%d%%", 0, 5));
	help("Of everything sent to the wheel. The wheel's own driver strength still applies on top.");
	static const char *const models[] = {"Arcade (the game's own force)", "Telemetry (from the car's state)"};
	ImGui::SetNextItemWidth(300 * L.scale);
	edited(L, ui::Combo("Force model", &f.model, models, 2));
	help("Arcade: the force the cabinet's wheel got. Telemetry: built from the car itself - grip and speed, drifts, the engine, "
	     "gear changes, hits from walls and other cars with their side, the road under the wheels. Outside a race (menus, attract) "
	     "the game's own force stays.");
	if (f.model == 1)
	{
		ui::SeparatorText("Telemetry effects (100% as designed)");
		const auto notch = [&](const char *label, int &v, const char *tip) {
			if (console::on) { edited(L, ui::SliderInt(label, &v, 0, 200, "%d%%", 0, 5)); help(tip); return; }
			ImGui::SetNextItemWidth(300 * L.scale);
			if (ui::SliderInt(label, &v, 0, 200, "%d%%"))
			{
				v = std::clamp((v + 2) / 5 * 5, 0, 200);   // rests in steps of 5
				L.dirty = true;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { v = 100; L.dirty = true; }
			// small notches under the slider: every 10%, a longer one at 0, 100 and 200
			const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
			const float w = 300 * L.scale, grab = ImGui::GetStyle().GrabMinSize, pad = ImGui::GetStyle().FramePadding.x;
			ImDrawList *dl = ImGui::GetWindowDrawList();
			for (int k = 0; k <= 20; k++)
			{
				const float x = a.x + pad + grab * 0.5f + (w - 2 * pad - grab) * float(k) / 20.0f;
				const float h = k % 10 == 0 ? 9.0f : k % 2 == 0 ? 6.0f : 4.0f;
				dl->AddLine(ImVec2(x, b.y - h * L.scale), ImVec2(x, b.y), ImGui::GetColorU32(ImGuiCol_Text, k % 10 == 0 ? 0.9f : 0.55f), 1.5f * L.scale);
			}
			help(tip);
		};
		notch("Overall", f.master, console::on ? "All telemetry effects together." : "All telemetry effects together. Double-click a slider: back to 100%.");
		notch("Self-aligning", f.aligning, "The front wheels' pull back towards where the car travels; grows with the speed.");
		notch("Cornering load", f.cornering, "The wheel gets heavier with the sideways force in a corner.");
		notch("Drift (counter-steer)", f.slip, "In a slide the wheel is drawn to the counter-steer: the angle the car slides at.");
		notch("Traction loss", f.traction, "The wheel goes light and judders while the tyres slide or spin at the start.");
		notch("Damping by speed", f.damping, "A light, speed dependent resistance against turning the wheel.");
		notch("Resistance standing", f.standstill, "The wheel turns heavily while the car stands or crawls.");
		notch("Engine", f.engine, "The engine's hum follows the revs.");
		notch("Revving", f.rev, "Revved standing or slow (the start line): the wheel shakes with the revs, the rev limiter buzzes.");
		notch("Gear changes", f.shift, "A short jolt at each gear change.");
		notch("Collisions", f.collision, "Hard hits and sudden losses of speed: a kick to the side the car is thrown to.");
		notch("Cars from the side", f.contact, "Another car pushes from the left or the right: the wheel is pushed that way.");
		notch("Walls", f.wall, "Hitting and scraping along a wall: a kick, then the wheel is held away from the wall.");
		notch("Road surface", f.surface, "The road's rumble, from the suspension: rougher ground shakes more, faster with the speed.");
		notch("Bumps and landings", f.bump, "Road seams, kerbs and touching down after a jump.");
		notch("Brakes", f.brake, "A light judder while braking hard at speed.");
		notch("Game force outside a race", f.menu, "The game's own force in menus, attract and results.");
		notch("Menu clicks", f.notches, "Choosing a car or a course: a short click each time the choice moves (with its sound), a short buzz on confirming. Nothing while the game loads.");
	}
	edited(L, ui::Checkbox("Invert direction", &f.invert));
	ui::SameLine();
	if (ui::Button("Detect direction"))
	{
		bool inv = f.invert;
		std::string msg;
		if (L.ctl.ffb_detect_direction(L.window, inv, msg)) { f.invert = inv; L.dirty = true; }
		L.status = msg;
	}
	help("Tick \"Invert direction\" if the wheel pulls to the side instead of to the centre. Detect: briefly pushes the wheel and watches which way the steering axis moves, then sets the direction. Keep your hands off the wheel.");
	if (ui::Button("Test wheel (short pulse)", ImVec2(220 * L.scale, 0)))
		L.status = (tgt >= 0 && L.hub.test_pulse(tgt)) ? "Test pulse sent to " + L.hub.info(tgt).name
		                                               : "No wheel with a motor found.";
	ui::SeparatorText("Gamepad rumble");
	edited(L, ui::Checkbox("Rumble on gamepads (XInput and SDL3)", &f.rumble));
	ImGui::SetNextItemWidth(300 * L.scale);
	edited(L, ui::SliderInt("Rumble strength", &f.rumble_strength, 0, 200, "%d%%", 0, 5));
	ImGui::Spacing();
	if (ui::Button("Test rumble (short pulse)", ImVec2(220 * L.scale, 0)))
	{
		// the gamepads only: the wheel has its own test button above
		int sent = 0; std::string names;
		for (int i = 0; i < L.hub.count(); i++)
			if (L.hub.info(i).backend != Backend::DInput && L.hub.info(i).ffb && L.hub.test_pulse(i)) { names = L.hub.info(i).name; sent = 1; break; }
		L.status = sent ? "Rumble pulse sent to " + names : "No gamepad with rumble connected.";
	}
	if (!L.status.empty()) { ui::SameLine(); ImGui::TextDisabled("%s", L.status.c_str()); }
	L.hub.tick();
}

} // namespace

void page_controls(ControlsPage &L)
{
	if (!L.ignore_loaded)
	{
		L.ignore_loaded = true;
		std::snprintf(L.ignore_buf, sizeof(L.ignore_buf), "%s", L.s.controls.ignore_devices.c_str());
	}
	if (console::on)
	{
		static const char *const parts[] = {"Bindings", "Analog", "Force feedback", "Devices"};
		console::tabs(parts, 4, L.part);
		switch (L.part)
		{
		case 0: controls_bindings(L); break;
		case 1: controls_analog(L); break;
		case 2: controls_ffb(L); break;
		default: controls_devices(L); break;
		}
	}
	else if (ImGui::BeginTabBar("ctl"))
	{
		auto sel = [&](int n) { return L.tab == n ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
		if (ImGui::BeginTabItem("Bindings", nullptr, sel(0))) { controls_bindings(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Analog", nullptr, sel(1))) { controls_analog(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Force feedback", nullptr, sel(2))) { controls_ffb(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Devices", nullptr, sel(3))) { controls_devices(L); ImGui::EndTabItem(); }
		L.tab = -1;
		ImGui::EndTabBar();
	}
	capture_popup(L);
}

void feed_nav(ControlsPage &L)
{
	ImGuiIO &io = ImGui::GetIO();
	Controls::MenuNav n;
	// (while a button is being learnt it belongs to that; on the Analog page a stick is tried out and does not move the menu)
	// (in the game's menu up / down stay: it is the steering that is tried out, and a stick alone could not leave the page)
	if (L.cap == Cap::None)
	{
		n = L.ctl.menu_nav(!L.analog_shown);
		if (L.analog_shown && L.panel) { const Controls::MenuNav stick = L.ctl.menu_nav(); n.up |= stick.up; n.down |= stick.down; }
	}
	// (a button just learnt is still held: it moves the menu only once let go)
	const bool any = n.up || n.down || n.left || n.right || n.accept || n.back || n.prev || n.next;
	L.nav_wait = L.cap != Cap::None || (L.nav_wait && any);
	if (L.nav_wait) n = {};
	L.analog_shown = false;
	io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
	io.AddKeyEvent(ImGuiKey_GamepadDpadUp, n.up);
	io.AddKeyEvent(ImGuiKey_GamepadDpadDown, n.down);
	io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, n.left);
	io.AddKeyEvent(ImGuiKey_GamepadDpadRight, n.right);
	io.AddKeyEvent(ImGuiKey_GamepadFaceDown, n.accept);
	io.AddKeyEvent(ImGuiKey_GamepadFaceRight, n.back);
	io.AddKeyEvent(ImGuiKey_GamepadL1, n.prev);
	io.AddKeyEvent(ImGuiKey_GamepadR1, n.next);
}

} // namespace td3
