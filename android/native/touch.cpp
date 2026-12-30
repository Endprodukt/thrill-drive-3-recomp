// The touch screen as a gamepad: the fingers move a virtual SDL gamepad, which the game reads like every other pad
// (src/td3_sdl_pads.cpp, default bindings of src/td3_settings.cpp). Left half: steering, wherever the finger comes down.
// Right side: pedals and gears. While a real pad is connected the buttons stay hidden until the screen is touched.
#include "touch.h"

#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "raylib.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace
{
	struct Spot { const char *label; float x, y, r; int button, trigger; };   // in heights of the screen; x from the right edge, or from the left where negative
	constexpr Spot kSpots[] = {
		{"GAS", 0.24f, 0.74f, 0.155f, -1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},
		{"BRAKE", 0.58f, 0.82f, 0.115f, -1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER},
		{"GEAR +", 0.17f, 0.43f, 0.085f, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1},
		{"GEAR -", 0.40f, 0.50f, 0.085f, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, -1},
		{"START", 0.15f, 0.12f, 0.075f, SDL_GAMEPAD_BUTTON_START, -1},
		{"COIN", 0.36f, 0.12f, 0.075f, SDL_GAMEPAD_BUTTON_BACK, -1},
		{"MENU", -0.12f, 0.32f, 0.065f, SDL_GAMEPAD_BUTTON_GUIDE, -1},
	};
	constexpr int kCount = static_cast<int>(sizeof(kSpots) / sizeof(*kSpots));
	constexpr float kLock = 0.26f;   // from the centre to full lock, in heights of the screen

	std::atomic<PS2Runtime *> g_runtime{nullptr};
	std::atomic<bool> g_menu{false};
	SDL_Joystick *g_pad = nullptr;
	bool g_started = false;
	SDL_FingerID g_steering = 0;
	float g_from = 0.0f, g_fromY = 0.0f;
	double g_touched = -100.0;

	// The main thread stands still while the app is in the background, the game's own threads do not: they are stopped here.
	bool SDLCALL lifecycle(void *, SDL_Event *event)
	{
		if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND || event->type == SDL_EVENT_DID_ENTER_FOREGROUND)
			if (PS2Runtime *runtime = g_runtime.load())
				runtime->eeScheduler().setPaused(event->type == SDL_EVENT_WILL_ENTER_BACKGROUND || g_menu.load());
		return true;
	}

	void start()
	{
		g_started = true;
		SDL_AddEventWatch(lifecycle, nullptr);
		SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");         // a finger is the menu's mouse (raylib turns that off)
		SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
		// raylib counts pads by SDL's ids, which only grow, in a list of four; the game reads the pads itself
		for (Uint32 type = SDL_EVENT_JOYSTICK_AXIS_MOTION; type <= SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED; ++type) SDL_SetEventEnabled(type, false);
		SDL_InitSubSystem(SDL_INIT_GAMEPAD);
		SDL_VirtualJoystickDesc pad;
		SDL_INIT_INTERFACE(&pad);
		pad.type = SDL_JOYSTICK_TYPE_GAMEPAD;
		pad.name = "Touch screen";
		pad.naxes = SDL_GAMEPAD_AXIS_COUNT;
		pad.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1u;
		pad.nbuttons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1;
		pad.button_mask = (1u << pad.nbuttons) - 1u;
		const SDL_JoystickID id = SDL_AttachVirtualJoystick(&pad);
		g_pad = id ? SDL_OpenJoystick(id) : nullptr;
		if (!g_pad) TraceLog(LOG_WARNING, "TOUCH: no virtual gamepad: %s", SDL_GetError());
	}

	bool otherPad()
	{
		static double next = 0.0;
		static bool there = false;
		if (GetTime() < next) return there;
		next = GetTime() + 1.0;
		int n = 0;
		SDL_JoystickID *ids = SDL_GetGamepads(&n);
		there = false;
		for (int i = 0; ids && i < n; ++i) there |= !SDL_IsJoystickVirtual(ids[i]);
		SDL_free(ids);
		return there;
	}

	// A finger moving up or down in the menu takes the list along; what it came down on is let go then
	void scroll(bool down, SDL_FingerID id, Vector2 at)
	{
		static SDL_FingerID finger = 0;
		static Vector2 from{}, last{};
		static bool dragging = false;
		if (!down) { finger = 0; return; }
		if (id != finger)
		{
			finger = id, from = last = at, dragging = false;
			return;
		}
		if (!dragging && std::fabs(at.y - from.y) > 0.03f * static_cast<float>(GetRenderHeight()) && std::fabs(at.y - from.y) > 1.5f * std::fabs(at.x - from.x))
		{
			dragging = true;
			ImGui::ClearActiveID();
		}
		if (dragging)
		{
			ImGuiWindow *window = ImGui::GetCurrentContext()->HoveredWindow;
			while (window && window->ScrollMax.y <= 0.0f) window = window->ParentWindow;
			if (window) ImGui::SetScrollY(window, window->Scroll.y - (at.y - last.y));
		}
		last = at;
	}

	Vector2 centre(const Spot &s, float width, float height)
	{
		return {s.x < 0.0f ? -s.x * height : width - s.x * height, s.y * height};
	}
}

void td3TouchFrame(PS2Runtime &runtime, bool menuOpen, bool loading)
{
	g_runtime = &runtime;
	g_menu = menuOpen;
	if (!g_started) start();
	if (!g_pad) return;

	const float width = static_cast<float>(GetRenderWidth()), height = static_cast<float>(GetRenderHeight());
	bool held[SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1]{}, pressed[kCount]{}, steering = false;
	float triggers[2]{}, wheel = 0.0f;
	SDL_FingerID menuFinger = 0;
	Vector2 menuAt{};

	int devices = 0;
	SDL_TouchID *screens = SDL_GetTouchDevices(&devices);
	for (int d = 0; screens && d < devices; ++d)
	{
		if (SDL_GetTouchDeviceType(screens[d]) != SDL_TOUCH_DEVICE_DIRECT) continue;
		int count = 0;
		SDL_Finger **fingers = SDL_GetTouchFingers(screens[d], &count);
		for (int i = 0; fingers && i < count; ++i)
		{
			const Vector2 at{fingers[i]->x * width, fingers[i]->y * height};
			g_touched = GetTime();
			if (menuOpen)
			{
				if (i == 0) menuFinger = fingers[i]->id, menuAt = at;
				continue;
			}
			if (fingers[i]->id == g_steering)
			{
				steering = true;
				wheel = std::clamp((at.x - g_from) / (kLock * height), -1.0f, 1.0f);
				continue;
			}
			// the nearest button, a little beyond its edge too: nobody looks at a thumb while driving
			int best = -1;
			float least = 1.25f;
			for (int s = 0; s < kCount; ++s)
			{
				const Vector2 c = centre(kSpots[s], width, height);
				const float away = std::hypot(at.x - c.x, at.y - c.y) / (kSpots[s].r * height);
				if (away < least) least = away, best = s;
			}
			if (best >= 0)
			{
				pressed[best] = true;
				if (kSpots[best].button >= 0) held[kSpots[best].button] = true;
				else triggers[kSpots[best].trigger - SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = 1.0f;
			}
			else if (!g_steering && at.x < width * 0.5f)
			{
				g_steering = fingers[i]->id;
				g_from = at.x, g_fromY = at.y;
				steering = true;
			}
		}
		SDL_free(fingers);
	}
	SDL_free(screens);
	if (!steering) g_steering = 0;
	if (ImGui::GetCurrentContext()) scroll(menuFinger != 0, menuFinger, menuAt);

	// the keyboard comes up for the menu's text fields only
	static bool typing = false;
	const bool type = menuOpen && ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput;
	if (type != typing)
	{
		typing = type;
		SDL_Window *window = static_cast<SDL_Window *>(GetWindowHandle());
		SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, type ? "1" : "0");
		SDL_StopTextInput(window);
		if (type) SDL_StartTextInput(window);
	}

	// Android's back button opens the menu, and goes back in it
	int keys = 0;
	const bool *key = SDL_GetKeyboardState(&keys);
	if (key && SDL_SCANCODE_AC_BACK < keys && key[SDL_SCANCODE_AC_BACK]) held[menuOpen ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_GUIDE] = true;

	SDL_SetJoystickVirtualAxis(g_pad, SDL_GAMEPAD_AXIS_LEFTX, static_cast<Sint16>(wheel * 32767.0f));
	for (int t = 0; t < 2; ++t) SDL_SetJoystickVirtualAxis(g_pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER + t, triggers[t] > 0.0f ? SDL_JOYSTICK_AXIS_MAX : SDL_JOYSTICK_AXIS_MIN);
	for (int b = 0; b <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT; ++b) SDL_SetJoystickVirtualButton(g_pad, b, held[b]);

	if (menuOpen || loading || (otherPad() && GetTime() - g_touched > 4.0)) return;
	for (int s = 0; s < kCount; ++s)
	{
		const Vector2 c = centre(kSpots[s], width, height);
		const float r = kSpots[s].r * height;
		DrawCircleV(c, r, Fade(pressed[s] ? Color{255, 150, 30, 255} : Color{15, 18, 24, 255}, pressed[s] ? 0.45f : 0.30f));
		DrawRing(c, r * 0.95f, r, 0.0f, 360.0f, 48, Fade(WHITE, 0.45f));
		const int size = std::max(10, static_cast<int>(r * 0.42f));
		DrawText(kSpots[s].label, static_cast<int>(c.x) - MeasureText(kSpots[s].label, size) / 2, static_cast<int>(c.y) - size / 2, size, Fade(WHITE, 0.8f));
	}
	// the steering: where the finger came down and how far it is from there
	const Vector2 c = g_steering ? Vector2{g_from, g_fromY} : Vector2{0.42f * height, 0.74f * height};
	const float half = kLock * height, thick = 0.05f * height;
	DrawRectangleRounded({c.x - half - thick, c.y - thick, 2.0f * (half + thick), 2.0f * thick}, 1.0f, 16, Fade(Color{15, 18, 24, 255}, 0.30f));
	DrawCircleV({c.x + wheel * half, c.y}, thick * 1.5f, Fade(g_steering ? Color{255, 150, 30, 255} : WHITE, g_steering ? 0.55f : 0.35f));
}
