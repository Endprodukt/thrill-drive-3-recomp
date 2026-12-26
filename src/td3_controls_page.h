// The controls pages of the menu: bindings, analog response, force feedback, devices. From the MidV Recomp Launcher.
#pragma once

#include "td3_controls.h"

namespace td3
{

struct ControlsPage
{
	enum class Cap { None, Key, Pad, Axis };   // what is being bound

	Settings &s;
	InputHub &hub;
	Controls &ctl;
	HWND window = nullptr;                     // the motor and the devices belong to it
	float scale = 1.0f;
	bool dirty = false;
	std::string status;

	int tab = 0;                               // to open with, once; -1 afterwards
	int part = 0;                              // the same in the game's menu
	bool panel = false;                        // shown in the game's menu (td3_console_ui.h)
	int selected_device = 0;
	bool analog_shown = false;                 // the Analog page was drawn last frame: the sticks do not move the menu
	bool nav_wait = false;       // a button was just learnt: the pad does not move the menu until it is let go
	char ignore_buf[256] = {};                 // the text being edited
	bool ignore_loaded = false;
	Cap cap = Cap::None;
	std::string cap_action;
	int cap_slot = 0;
	bool cap_steer_left = true;
	double cap_started = 0;
	float cap_live = 0;

	ControlsPage(Settings &settings, InputHub &h, Controls &c) : s(settings), hub(h), ctl(c) {}
};

void page_controls(ControlsPage &page);
// Moves the menu with every device's hat, d-pad and stick; call before ImGui::NewFrame.
void feed_nav(ControlsPage &page);

} // namespace td3
