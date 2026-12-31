// From the MidV Recomp (pc/src/input/controls.h).
// Turns keyboard + every attached controller into the cabinet's inputs, following the bindings.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "td3_devices.h"
#include "td3_settings.h"
#include "td3_telemetry.h"

namespace td3
{

// MAME key names <-> Windows virtual keys ("LEFT", "LCONTROL", "F2", "5", ...; KEYCODE_ prefix accepted)
int mame_key_to_vk(const std::string &name);          // 0 = NONE / unknown
std::string vk_to_mame_key(int vk);                   // "" if the key has no MAME name
std::string key_display_name(const std::string &mame);   // "Left Ctrl"
// Several bindings of one action (a key or button each, any of them works): MAME's "OR" between them, in [digital] and
// [gamepad] alike ("LEFT OR A", "XInput | 1 OR Fanatec | 5")
inline constexpr const char *kBindingOr = " OR ";
std::vector<std::string> split_bindings(const std::string &b);    // (empty parts and NONE left out)
std::string join_bindings(const std::vector<std::string> &list);  // "" for none
// whether a key (MAME name) is bound to any action: Esc quits a game only while it is not (it can be bound, 17 Dec 2026)
bool key_bound_anywhere(const ControlSettings &c, const char *mame);

// A controller stick's push (-1..1, after the deadzone) through the stick steering's sensitivity and linearity (percent,
// ControlSettings): the wheel's position in direct mode (clamp it to -1..1), the turning speed's share in relative mode.
float stick_shape(float v, int sensitivity, int linearity);
// What steers: nothing analog, a wheel (1:1), a bound axis of another device (a stick), an Xbox pad's left stick unbound.
enum SteerSource { kSteerNone = 0, kSteerWheel, kSteerStick, kSteerPadStick };
// The steering's answer to a raw axis value (-1..1, the direction already turned): the wheel's position, or in relative
// mode with a stick the turning speed's share; with the deadzone, range, and for a stick sensitivity and linearity.
float steer_response(float raw, int source, const ControlSettings &c);
// Direct mode with a stick: the wheel follows the stick's answer (`target`) at a limited speed - `smoothing_ms` from the
// centre to full lock, back towards the centre twice as fast (letting go straightens the car at once); 0: the wheel is
// the answer. `frames`: emulated frames since the last call.
float stick_follow(float wheel, float target, int smoothing_ms, float frames = 1.0f);
// A pedal's or trigger's answer to its travel (0..1): deadzone, full point, linearity (percent, ControlSettings).
float pedal_response(float p, int deadzone, int full, int linearity);
// relative mode: the wheel's travel per emulated frame at a shaped push of 1 (centre to full lock in about a quarter second)
constexpr float kStickTurnRate = 1.0f / 14.5f;

// role of an analog control that is being learnt
enum class AxisRole { Steer, Accel, Brake };

// what the cabinet is told (td3_io.h passes it on to the game)
struct CabinetInputs
{
	bool coin = false, start = false, service = false, test = false, belt = false, gearUp = false, gearDown = false;
	float steer = 0, accel = 0, brake = 0;   // -1 left .. +1 right, 0..1
};

// The force the game wants, in the units of its steering board's command 0x0120
struct CabinetForce
{
	int torque = 0;                  // -127..127, positive pushes to the right
	int shake = 0, period = 0;       // strength and period of the vibration
	int damping = 0;
	bool live = false;               // false: the game computes no force now (paused, stopped)
};

class Controls
{
public:
	Controls(Settings &s, InputHub &hub) : m_s(s), m_hub(hub) {}

	// every frame of the window: polls the devices once and works out the cabinet's inputs. menu: the game is paused under
	// the options menu, whose stick moves the cursor - the relative stick steering keeps the wheel where it is.
	void update(CabinetInputs &out, bool window_focused, float dt, bool menu = false);
	// where the state of a key (Windows virtual key) comes from; empty: Windows itself
	std::function<bool(int)> key_source;

	// ---- live monitor for the launcher ---------------------------------------------------------
	float steer_value() const { return m_steer_out; }        // -1..1 as sent to the game
	bool stick_steering() const { return m_steer_src == kSteerStick || m_steer_src == kSteerPadStick; }   // a stick (not a wheel) steers
	int steer_source() const { return m_steer_src; }         // SteerSource
	float steer_raw() const { return m_steer_raw; }          // the steering axis as read, -1..1 (direction turned)
	bool accel_analog() const { return m_accel_src; }        // a pedal or trigger works the accelerator
	bool brake_analog() const { return m_brake_src; }
	float accel_raw() const { return m_accel_raw; }          // its travel as read, 0..1
	float brake_raw() const { return m_brake_raw; }
	float accel_value() const { return m_accel_out; }
	float brake_value() const { return m_brake_out; }
	bool action_active(const std::string &id) const;
	// what moves the options menu, from the last update(): the hat / d-pad of every attached device and an Xbox pad's left
	// stick for the directions, the buttons of the "menu_accept" and "menu_back" actions; a plain joystick (no known pad, no
	// wheel) moves it with its x / y and takes its first two buttons. prev / next: a pad's shoulder buttons (the menu's tabs)
	struct MenuNav { bool up = false, down = false, left = false, right = false, accept = false, back = false, prev = false, next = false; };
	MenuNav menu_nav(bool sticks = true) const;   // sticks: false - the d-pad and hats only (a stick being tried out)
	const DeviceState *device_state(int i) const { return i >= 0 && i < int(m_states.size()) ? &m_states[size_t(i)] : nullptr; }

	// ---- binding capture (launcher) -------------------------------------------------------------
	// Keyboard: returns the MAME key name of the next key that goes down, "" while waiting.
	std::string poll_capture_key();
	// Buttons / hats: next button or hat direction on any device that goes down (Backspace handled by caller).
	void begin_capture();                                     // snapshot the resting state of every device
	bool poll_capture_button(std::string &binding, std::string &label);
	// Axes: the first axis that moves clearly away from where it rested. Learns the direction:
	//  steer - 'turn left' must be the direction asked for (want_negative); pedals - pressed direction,
	//  and whether the pedal rests at one end (full) or at the centre (half).
	bool poll_capture_axis(AxisRole role, bool steer_left_asked, AxisBinding &out, float &live);

	// human readable binding text
	std::string pad_label(const std::string &binding) const;
	std::string axis_label(const AxisBinding &b) const;
	bool binding_device_present(const std::string &device) const { return m_hub.find(device) >= 0; }

	// ---- force feedback / rumble ------------------------------------------------------------------
	// start (or restart) the motor on the right device; returns a status text for the UI
	std::string ffb_start(HWND game_window);
	void ffb_update(const CabinetForce &force);   // call every frame of the window
	void ffb_telemetry(const Telemetry &t, double now);   // every frame, for the telemetry force (FfbSettings::model 1)
	// a voice of the sound chip starts (any thread): the menus' sounds become clicks of the wheel (FfbSettings::model 1)
	static void ffb_sound(uint32_t startAddress);
	void ffb_stop();
	bool ffb_detect_direction(HWND owner, bool &invert_out, std::string &msg);   // wheel must be free to move
	const std::string &ffb_status() const { return m_ffb_status; }
	int ffb_target_device() const;
	// the devices the motor is looked for on, best first: the chosen or the steering device, then the other devices of the
	// same hardware (a wheel base that is two devices: the motor can be on the part that does not steer)
	std::vector<int> ffb_candidates() const;
	~Controls();

private:
	bool button_bound(const std::string &binding) const;
	bool key_down(const std::string &mame, bool focused) const;
	bool pad_down(const std::string &bindings) const;          // any of them ("... OR ...")
	bool pad_down_one(const std::string &binding) const;

	Settings &m_s;
	InputHub &m_hub;
	std::vector<DeviceState> m_states;
	std::vector<uint8_t> m_centred;   // x and y of this device were seen at rest in the middle: a stick, not a pedal

	// MAME analog accumulators (port units before sensitivity)
	struct Acc { float acc = 0; bool lastdigital = false; };
	Acc m_steer_acc, m_accel_acc, m_brake_acc;

	float m_steer_out = 0, m_accel_out = 0, m_brake_out = 0;
	float m_stick_wheel = 0;    // the wheel the relative stick steering turns
	float m_steer_raw = 0, m_accel_raw = 0, m_brake_raw = 0;
	int m_steer_src = kSteerNone;
	// the motor follows what steers now: a wheel, or a device Windows calls a joystick that the motor runs on (many wheel
	// bases are listed so; without this they got no force although the test pulse worked)
	bool m_steer_motor = false;
	bool m_accel_src = false, m_brake_src = false;
	std::vector<std::string> m_active;

	// capture
	std::vector<DeviceState> m_rest;
	std::vector<uint8_t> m_rest_valid;

	void fx_thread_start();
	void fx_thread_stop();
	struct FxState;
	FxState *m_fx = nullptr;

	std::string m_ffb_status = "off";
	HWND m_game_window = nullptr;
	int m_ffb_dev = -1;
};

} // namespace td3
