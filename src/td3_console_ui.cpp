#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

#include "td3_console_ui.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace td3
{

namespace console
{

bool on = false;
std::string help;
ImFont *head = nullptr;
float headSize = 32.0f;

namespace
{

bool g_mouse = false;       // the mouse was used last: only then its hovering counts beside the cursor
ImGuiID g_cursor = 0;       // the line the cursor is on, as last seen
ImGuiID g_wanted = 0;       // the line that gets it back
bool g_seen = false;        // it was seen in this picture
int g_lost = 0;             // for so many pictures it was not

ImGuiID g_row = 0;   // the line drawn last: what a page puts "on the same line" goes below it

// ---- sounds: two sine operators, one bending the other's phase (FM), as the boards of the time made theirs -----------

constexpr int kRate = 32000;
std::vector<uint8_t> g_wav[int(Sound::Count)];
int g_volume = 0;
ULONGLONG g_lastValue = 0;

// One note into `out` (added): from `at` seconds for `len`, the carrier gliding from f0 to f1 Hz, the modulator at
// `ratio` times that with `index` radians of bend at the start, dying away over `modDecay` seconds, the note over `decay`
void note(std::vector<float> &out, double at, double len, double f0, double f1, double ratio, double index, double modDecay, double decay, double gain)
{
	const size_t first = size_t(at * kRate), count = size_t(len * kRate);
	if (out.size() < first + count) out.resize(first + count, 0.0f);
	double phase = 0;
	for (size_t i = 0; i < count; i++)
	{
		const double t = double(i) / kRate;
		phase += 6.283185307179586 * f0 * std::pow(f1 / f0, t / len) / kRate;
		const double edge = std::min(1.0, t / 0.002) * std::min(1.0, (len - t) / 0.004);
		out[first + i] += float(gain * edge * std::exp(-t / decay) * std::sin(phase + index * std::exp(-t / modDecay) * std::sin(phase * ratio)));
	}
}

std::vector<uint8_t> toWav(const std::vector<float> &s, float volume)
{
	const uint32_t bytes = uint32_t(s.size() * 2);
	std::vector<uint8_t> w(44 + bytes);
	auto u32 = [&](size_t at, uint32_t v) { std::memcpy(&w[at], &v, 4); };
	auto u16 = [&](size_t at, uint16_t v) { std::memcpy(&w[at], &v, 2); };
	std::memcpy(&w[0], "RIFF", 4); u32(4, 36 + bytes); std::memcpy(&w[8], "WAVEfmt ", 8);
	u32(16, 16); u16(20, 1); u16(22, 1); u32(24, kRate); u32(28, kRate * 2); u16(32, 2); u16(34, 16);
	std::memcpy(&w[36], "data", 4); u32(40, bytes);
	for (size_t i = 0; i < s.size(); i++)
	{
		const int16_t v = int16_t(std::lround(std::clamp(s[i] * volume, -1.0f, 1.0f) * 32767.0f));
		std::memcpy(&w[44 + i * 2], &v, 2);
	}
	return w;
}

void upper(const char *text, char *out, size_t size)
{
	const char *const end = ImGui::FindRenderedTextEnd(text);
	size_t n = 0;
	for (; text + n < end && n + 1 < size; n++) out[n] = char(std::toupper(static_cast<unsigned char>(text[n])));
	out[n] = 0;
}

// ---- lines ------------------------------------------------------------------------------------------------------------

struct Row { ImVec2 a, b; bool lit, cursor, pressed, held; ImGuiID id; float pad; };

// the light behind the line under the cursor (or the mouse): fading to the right, a solid edge on the left
void light(ImDrawList *dl, const ImVec2 &a, const ImVec2 &b, float edge)
{
	dl->AddRectFilledMultiColor(a, b, accent(0.38f), accent(0.06f), accent(0.06f), accent(0.38f));
	dl->AddRectFilled(a, ImVec2(a.x + edge, b.y), accent());
}

bool selectable(const char *id, const ImVec2 &size)
{
	for (ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor}) ImGui::PushStyleColor(c, ImVec4(0, 0, 0, 0));
	const bool pressed = ImGui::Selectable(id, false, 0, size);
	ImGui::PopStyleColor(4);
	return pressed;
}

// as wide as the page, the name on the left (in two lines where it is long), `valueWidth` kept free on the right
Row line(const char *label, float valueWidth);

// Whether the cursor is on the widget just drawn; gives it the cursor when it is the one that lost it
bool underCursor()
{
	const ImGuiID id = ImGui::GetItemID();
	if (g_wanted && id == g_wanted)
	{
		g_wanted = 0;
		ImGui::SetNavCursorVisible(true);
		ImGui::SetKeyboardFocusHere(-1);
	}
	if (!ImGui::IsItemFocused() || !GImGui->NavCursorVisible) return false;
	g_cursor = id;
	return g_seen = true;
}
bool underMouse() { return g_mouse && ImGui::IsItemHovered(); }

Row line(const char *label, float valueWidth)
{
	const ImGuiStyle &st = ImGui::GetStyle();
	const float w = ImGui::GetContentRegionAvail().x, pad = st.FramePadding.x * 1.5f;
	const char *const end = ImGui::FindRenderedTextEnd(label);
	const float wrap = std::max(w - valueWidth - 4 * pad, w * 0.3f);
	const ImVec2 ts = ImGui::CalcTextSize(label, end, false, wrap);
	const float h = std::max(ImGui::GetFrameHeight() + st.FramePadding.y, ts.y + 2 * st.FramePadding.y);
	const ImVec2 a = ImGui::GetCursorScreenPos();
	ImGui::PushID(label);
	const bool pressed = selectable("##line", ImVec2(w, h));
	ImGui::PopID();
	Row r{a, ImVec2(a.x + w, a.y + h), false, false, pressed, ImGui::IsItemActive(), ImGui::GetItemID(), pad};
	r.cursor = underCursor();
	r.lit = r.cursor || underMouse();
	g_row = r.id;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if (r.lit) light(dl, r.a, r.b, std::max(3.0f, pad * 0.3f));
	dl->AddText(nullptr, 0.0f, ImVec2(a.x + pad * 1.4f, a.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text, r.lit ? 1.0f : 0.84f), label, end, wrap);
	return r;
}

// Left / right on the line under the cursor: -1 / +1 a press, again and again while held. The keys are the line's while
// it has the cursor: ImGui's own navigation would look for something beside it.
int stepped(const Row &r, bool repeat = true, float *held = nullptr)
{
	if (!r.cursor) return 0;
	int n = 0;
	for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow})
	{
		ImGui::SetKeyOwner(k, r.id);
		const int c = repeat ? ImGui::GetKeyPressedAmount(k, 0.35f, 0.05f) : ImGui::IsKeyPressed(k, false) ? 1 : 0;
		n += k == ImGuiKey_GamepadDpadLeft || k == ImGuiKey_LeftArrow ? -c : c;
		if (held) *held = std::max(*held, ImGui::GetKeyData(k)->DownDuration);
	}
	return n;
}

// The value at the line's right end, cut short with dots where it is longer than `maxWidth`. arrows: 1 one on each side
// while the line is lit (left / right change the value), 2 one pointing down (accept opens a list), 0 none
void value(const Row &r, const char *text, int arrows, ImU32 col, float maxWidth)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float fs = ImGui::GetFontSize(), aw = fs * 0.36f, gap = fs * 0.45f;
	const ImVec2 ts = ImGui::CalcTextSize(text, nullptr, false);
	const float right = r.b.x - r.pad * 1.4f, x1 = right - aw - gap, x0 = x1 - std::min(ts.x, maxWidth), cy = (r.a.y + r.b.y) * 0.5f;
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col));
	ImGui::RenderTextEllipsis(dl, ImVec2(x0, cy - ts.y * 0.5f), ImVec2(x1, cy + ts.y * 0.5f), x1, text, nullptr, &ts);
	ImGui::PopStyleColor();
	if (!r.lit) return;
	const float ah = fs * 0.30f;
	if (arrows == 1)
	{
		dl->AddTriangleFilled(ImVec2(x0 - gap, cy - ah), ImVec2(x0 - gap, cy + ah), ImVec2(x0 - gap - aw, cy), accent());
		dl->AddTriangleFilled(ImVec2(right - aw, cy - ah), ImVec2(right - aw, cy + ah), ImVec2(right, cy), accent());
	}
	else if (arrows == 2)
		dl->AddTriangleFilled(ImVec2(right - aw * 1.5f, cy - ah * 0.6f), ImVec2(right, cy - ah * 0.6f), ImVec2(right - aw * 0.75f, cy + ah * 0.7f), accent());
}

bool check(const char *label, bool *v)
{
	const Row r = line(label, ImGui::CalcTextSize("OFF").x + ImGui::GetFontSize() * 2.2f);
	const bool changed = r.pressed || stepped(r, false) != 0;
	if (changed) *v = !*v;
	value(r, *v ? "ON" : "OFF", 1, *v ? accent() : color(150, 158, 172), FLT_MAX);
	return changed;
}

// A number: a track with its mark and the number behind it. Left / right go a step (onto its multiples), held for a
// second at least a fortieth of the range at a time; the mouse drags the mark.
bool slider(const char *label, int *v, int lo, int hi, const char *fmt, int step)
{
	char text[64], widest[64];
	std::snprintf(widest, sizeof(widest), fmt, std::abs(lo) > std::abs(hi) ? lo : hi);
	const float fs = ImGui::GetFontSize(), avail = ImGui::GetContentRegionAvail().x;
	// (the number's room at least five figures wide: the tracks of a page's lines stand under each other)
	const float tw = std::max(ImGui::CalcTextSize(widest).x, ImGui::CalcTextSize("00000").x) + fs * 0.3f, track = std::clamp(avail * 0.26f, fs * 4.0f, fs * 11.0f);
	const Row r = line(label, track + tw + fs * 1.4f);
	const float right = r.b.x - r.pad * 1.4f, x1 = right - tw - fs * 0.7f, x0 = x1 - track, cy = (r.a.y + r.b.y) * 0.5f;
	int to = *v;
	float held = 0;
	if (const int n = stepped(r, true, &held))
	{
		const int by = held > 1.0f ? std::max(step, (hi - lo) / 40) : step;
		to += n * by;
		if (step > 1) to = n > 0 ? int(std::floor(double(to) / step)) * step : int(std::ceil(double(to) / step)) * step;
	}
	if (r.held && ImGui::IsMouseDown(0))
	{
		const float from = ImGui::GetIO().MouseClickedPos[0].x;
		if (from >= x0 - fs && from <= x1 + fs) to = lo + int(std::lround(std::clamp((ImGui::GetIO().MousePos.x - x0) / track, 0.0f, 1.0f) * float(hi - lo)));
	}
	to = std::clamp(to, lo, hi);
	const bool changed = to != *v;
	*v = to;
	std::snprintf(text, sizeof(text), fmt, to);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float th = std::max(2.0f, fs * 0.14f), mx = x0 + track * std::clamp(float(to - lo) / float(std::max(1, hi - lo)), 0.0f, 1.0f);
	dl->AddRectFilled(ImVec2(x0, cy - th), ImVec2(x1, cy + th), color(70, 78, 96), th);
	dl->AddRectFilled(ImVec2(x0, cy - th), ImVec2(mx, cy + th), accent(r.lit ? 1.0f : 0.75f), th);
	dl->AddRectFilled(ImVec2(mx - fs * 0.16f, cy - fs * 0.42f), ImVec2(mx + fs * 0.16f, cy + fs * 0.42f), r.lit ? color(255, 255, 255) : color(205, 210, 220), 2.0f);
	const ImVec2 ts = ImGui::CalcTextSize(text);
	dl->AddText(ImVec2(right - ts.x, cy - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), text);
	return changed;
}

// A list's line: accept opens it (Selectables, then ui::EndCombo). With `step` left / right go through the choices
// without opening it, and the line shows the two arrows.
bool beginList(const char *label, const char *preview, int *step)
{
	const float fs = ImGui::GetFontSize(), avail = ImGui::GetContentRegionAvail().x, maxWidth = avail * 0.55f;
	const Row r = line(label, std::min(ImGui::CalcTextSize(preview).x, maxWidth) + fs * 2.2f);
	if (step) *step = stepped(r);
	value(r, preview, step ? 1 : 2, ImGui::GetColorU32(ImGuiCol_Text), maxWidth);
	ImGui::PushID(label);
	if (r.pressed) ImGui::OpenPopup("##list");
	ImGui::SetNextWindowSizeConstraints(ImVec2(avail * 0.7f, 0), ImVec2(avail, ImGui::GetMainViewport()->Size.y * 0.6f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImGui::GetStyle().FramePadding);
	const bool open = ImGui::BeginPopup("##list");
	ImGui::PopStyleVar();
	if (open) return true;   // (its ID stays pushed until ui::EndCombo)
	ImGui::PopID();
	return false;
}

// ---- the keyboard on the screen, for a pad ----------------------------------------------------------------------------

// Before a text field is drawn: a pad's accept on it opens the keyboard instead of the field (which only a real one fills)
bool padOpens(ImGuiID field)
{
	ImGuiContext &g = *GImGui;
	if (g.NavActivateId != field || !ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown)) return false;
	g.NavActivateId = g.NavActivateDownId = g.NavActivatePressedId = 0;
	return true;
}

// The keyboard of the field just drawn, in that field's ID scope. true: taken over into `text`
bool keyboard(const char *label, char *text, size_t size, bool open, bool digits)
{
	static char edit[256];
	static bool upper = false;
	const char *const id = "##keyboard";
	if (open)
	{
		std::snprintf(edit, sizeof(edit), "%s", text);
		upper = false;
		ImGui::OpenPopup(id);
	}
	if (!ImGui::IsPopupOpen(id)) return false;
	const float fs = ImGui::GetFontSize(), gap = std::floor(fs * 0.25f), key = std::floor(fs * 2.1f), W = key * 10 + gap * 9;
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::floor(fs), std::floor(fs * 0.8f)));
	const bool shown = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar();
	if (!shown) return false;
	const size_t room = digits ? 5 : std::min(size, sizeof(edit)) - 1;   // (numbers: ports)
	bool remove = ImGui::IsKeyPressed(ImGuiKey_GamepadL1), done = ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false);
	const bool cancel = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	const auto put = [&](char c) { const size_t n = std::strlen(edit); if (n < room) edit[n] = c, edit[n + 1] = 0; };
	ImGui::TextUnformatted(label, ImGui::FindRenderedTextEnd(label));
	// what is written so far; its end where it is longer than the line
	{
		const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + W, a.y + key);
		ImDrawList *dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBg), 3.0f);
		const float w = ImGui::CalcTextSize(edit).x, x = std::min(a.x + fs * 0.6f, b.x - fs * 0.8f - w), y = a.y + (key - fs) * 0.5f;
		dl->PushClipRect(a, b, true);
		dl->AddText(ImVec2(x, y), ImGui::GetColorU32(ImGuiCol_Text), edit);
		dl->AddRectFilled(ImVec2(x + w + 2, y), ImVec2(x + w + 2 + std::max(2.0f, fs * 0.1f), y + fs), ImGui::GetColorU32(ImGuiCol_NavCursor));
		dl->PopClipRect();
		ImGui::Dummy(ImVec2(W, key));
	}
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
	const auto row = [&](const char *keys, float width) {
		for (const char *k = keys; *k; k++)
		{
			const char name[2] = {upper ? char(std::toupper(static_cast<unsigned char>(*k))) : *k, 0};
			if (k != keys) ImGui::SameLine();
			ImGui::PushID(*k);
			if (ImGui::Button((std::string(name) + "###key").c_str(), ImVec2(width, key))) put(name[0]);
			ImGui::PopID();
			if (ImGui::IsWindowAppearing() && *k == '1') ImGui::SetItemDefaultFocus();
		}
	};
	if (digits)
	{
		const float third = std::floor((W - 2 * gap) / 3);
		row("123", third); row("456", third); row("789", third);
		remove |= ImGui::Button("Delete", ImVec2(third, key));
		ImGui::SameLine(); row("0", third);
		ImGui::SameLine(); done |= ImGui::Button("Done", ImVec2(third, key));
	}
	else
	{
		row("1234567890", key); row("qwertyuiop", key); row("asdfghjkl-", key); row("zxcvbnm.:_", key);
		const float fourth = std::floor((W - 3 * gap) / 4);
		if (ImGui::Button(upper ? "abc###case" : "ABC###case", ImVec2(fourth, key))) upper = !upper;
		ImGui::SameLine(); if (ImGui::Button("Space", ImVec2(fourth, key))) put(' ');
		ImGui::SameLine(); remove |= ImGui::Button("Delete", ImVec2(fourth, key));
		ImGui::SameLine(); done |= ImGui::Button("Done", ImVec2(fourth, key));
	}
	ImGui::PopStyleVar();
	ImGui::TextDisabled("LB  Delete      RB  Done      B  Cancel");
	if (remove)
		if (const size_t n = std::strlen(edit)) edit[n - 1] = 0;
	const bool taken = done && !cancel && std::strcmp(edit, text) != 0;
	if (taken) std::snprintf(text, size, "%s", edit);
	if (done || cancel) ImGui::CloseCurrentPopup();
	ImGui::NavMoveRequestTryWrapping(ImGui::GetCurrentWindow(), ImGuiNavMoveFlags_LoopX | ImGuiNavMoveFlags_LoopY);
	ImGui::EndPopup();
	return taken;
}

// a text field: its name on the left like the other lines', the field on the right; the next widget is the field
void field(const char *label)
{
	const float pad = ImGui::GetStyle().FramePadding.x * 1.5f * 1.4f, w = ImGui::GetContentRegionAvail().x;
	ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
	const float x = ImGui::GetCursorPosX();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(label, ImGui::FindRenderedTextEnd(label));
	ImGui::SameLine(x + w * 0.5f);
	ImGui::SetNextItemWidth(w * 0.5f - 2 * pad);
}

} // namespace

ImU32 color(int r, int g, int b, float a) { return IM_COL32(r, g, b, int(255.0f * std::clamp(a * ImGui::GetStyle().Alpha, 0.0f, 1.0f))); }
ImU32 accent(float a) { return color(255, 184, 36, a); }

void setSound(int volume)
{
	volume = std::clamp(volume, 0, 100);
	if (volume == g_volume) return;
	g_volume = volume;
	PlaySoundA(nullptr, nullptr, 0);   // (it reads from the buffers made anew here)
	if (!volume) return;
	const float v = float(volume) / 100.0f;
	std::vector<float> s;
	const auto keep = [&](Sound sound) { g_wav[int(sound)] = toWav(s, v); s.clear(); };
	// (quiet beside the game's sound: a third of full scale at most)
	note(s, 0, 0.040, 880, 880, 2.0, 1.6, 0.010, 0.012, 0.26); keep(Sound::Move);
	note(s, 0, 0.050, 1318.5, 1318.5, 1.0, 1.2, 0.012, 0.016, 0.24); keep(Sound::Value);
	note(s, 0, 0.060, 659.3, 659.3, 2.0, 2.2, 0.030, 0.040, 0.26); note(s, 0.055, 0.170, 987.8, 987.8, 2.0, 2.2, 0.050, 0.060, 0.28); keep(Sound::Select);
	note(s, 0, 0.060, 659.3, 659.3, 2.0, 1.8, 0.030, 0.040, 0.26); note(s, 0.055, 0.150, 440.0, 440.0, 2.0, 1.8, 0.040, 0.050, 0.28); keep(Sound::Back);
	note(s, 0, 0.190, 220, 1320, 0.5, 3.0, 0.120, 0.110, 0.24); note(s, 0.150, 0.160, 1320, 1320, 2.0, 1.5, 0.040, 0.050, 0.20); keep(Sound::Open);
}

void play(Sound sound)
{
	if (!g_volume) return;
	// (a value held or dragged changes every picture: a blip every tenth of a second is enough)
	if (sound == Sound::Value)
	{
		const ULONGLONG now = GetTickCount64();
		if (now - g_lastValue < 90) return;
		g_lastValue = now;
	}
	PlaySoundA(reinterpret_cast<LPCSTR>(g_wav[int(sound)].data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void beginFrame()
{
	const ImGuiIO &io = ImGui::GetIO();
	if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || ImGui::IsMouseClicked(0)) g_mouse = true;
	for (ImGuiKey k : {ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1,
	                   ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Enter, ImGuiKey_Escape})
		if (ImGui::IsKeyPressed(k, false)) g_mouse = false;
	g_seen = false;
}

bool endFrame(bool idle)
{
	const bool missed = g_wanted != 0;   // (the line it was on is gone)
	g_wanted = 0;
	g_lost = g_seen || g_mouse || !idle ? 0 : g_lost + 1;
	if (missed) return false;
	if (g_lost == 3) g_wanted = g_cursor;
	return g_lost < 12;
}

bool entry(const char *label, bool opens)
{
	char text[64];
	upper(label, text, sizeof(text));
	ImFont *const f = head ? head : ImGui::GetFont();
	const float fs = headSize * 0.75f, w = ImGui::GetContentRegionAvail().x, h = fs * 1.4f, pad = fs * 0.5f;
	const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
	ImGui::PushID(label);
	const bool pressed = selectable("##entry", ImVec2(w, h));
	ImGui::PopID();
	const bool lit = underCursor() || underMouse();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if (lit) light(dl, a, b, std::max(3.0f, fs * 0.16f));
	dl->AddText(f, fs, ImVec2(a.x + pad + (lit ? fs * 0.25f : 0.0f), a.y + (h - fs) * 0.5f), lit ? color(255, 255, 255) : color(196, 204, 220), text);
	if (opens)
	{
		const float cy = (a.y + b.y) * 0.5f, ah = fs * 0.24f, x = b.x - pad;
		dl->AddTriangleFilled(ImVec2(x - ah * 1.2f, cy - ah), ImVec2(x - ah * 1.2f, cy + ah), ImVec2(x, cy), lit ? accent() : color(110, 118, 136));
	}
	return pressed;
}

bool row(const char *label, const char *text, bool active)
{
	const float maxWidth = ImGui::GetContentRegionAvail().x * 0.55f;
	const Row r = line(label, std::min(ImGui::CalcTextSize(text).x, maxWidth) + ImGui::GetFontSize() * 2.2f);
	value(r, text, 0, active ? accent() : color(150, 158, 172), maxWidth);
	return r.pressed;
}

bool list(const char *label, const char *text) { return beginList(label, text, nullptr); }

bool tabs(const char *const *names, int count, int &current)
{
	ImFont *const f = head ? head : ImGui::GetFont();
	const float fs = headSize * 0.62f, w = ImGui::GetContentRegionAvail().x, h = fs * 1.9f;
	const ImVec2 a = ImGui::GetCursorScreenPos();
	const bool pressed = selectable("##tabs", ImVec2(w, h));
	const ImGuiID id = ImGui::GetItemID();
	const bool cursor = underCursor(), hovered = underMouse();
	g_row = id;
	int to = current;
	if (cursor)
		for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow})
		{
			ImGui::SetKeyOwner(k, id);
			if (ImGui::IsKeyPressed(k, false)) to += k == ImGuiKey_GamepadDpadLeft || k == ImGuiKey_LeftArrow ? -1 : 1;
		}
	if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false)) to--;
		if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false)) to++;
	}
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float tab = w / float(count), rule = std::max(2.0f, fs * 0.14f);
	dl->AddRectFilled(ImVec2(a.x, a.y + h - std::max(1.0f, rule * 0.4f)), ImVec2(a.x + w, a.y + h), accent(0.35f));
	for (int i = 0; i < count; i++)
	{
		const ImVec2 t0(a.x + tab * float(i), a.y), t1(t0.x + tab, a.y + h);
		const bool over = hovered && ImGui::GetIO().MousePos.x >= t0.x && ImGui::GetIO().MousePos.x < t1.x, open = i == current;
		if (over && pressed && ImGui::IsMouseReleased(0)) to = i;
		if (open && cursor) light(dl, t0, ImVec2(t1.x, t1.y - rule), 0.0f);
		else if (open || over) dl->AddRectFilled(t0, ImVec2(t1.x, t1.y - rule), color(255, 255, 255, open ? 0.07f : 0.04f));
		if (open) dl->AddRectFilled(ImVec2(t0.x, t1.y - rule), t1, accent());
		char text[48];
		upper(names[i], text, sizeof(text));
		// (a name wider than its tab: smaller letters)
		float size = fs, tw = f->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
		if (tw > tab - fs * 0.6f) { size *= (tab - fs * 0.6f) / tw; tw = tab - fs * 0.6f; }
		dl->AddText(f, size, ImVec2(t0.x + (tab - tw) * 0.5f, a.y + (h - rule - size) * 0.5f), open ? color(255, 255, 255) : color(170, 178, 196), text);
	}
	ImGui::Dummy(ImVec2(1, ImGui::GetFontSize() * 0.2f));
	to = std::clamp(to, 0, count - 1);
	if (to == current) return false;
	current = to;
	play(Sound::Value);
	return true;
}

float barHeight() { return ImGui::GetMainViewport()->Size.y * 58.0f / 760.0f; }

// The bar along the lower edge: what to press, a pad's button and the keyboard's key each; with `does` also a button for
// the mouse. Narrower than its hints the window makes them smaller.
void bar(ImDrawList *dl, const Hint *hints, int count)
{
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 o = vp->Pos, mouse = ImGui::GetIO().MousePos;
	const float W = vp->Size.x, H = vp->Size.y, high = barHeight(), y0 = o.y + H - high, cy = y0 + high * 0.5f;
	ImFont *font = ImGui::GetFont();
	const auto width = [&](const char *t, float size) { return font->CalcTextSizeA(size, FLT_MAX, 0, t).x; };
	const auto text = [&](float x, float size, ImU32 c, const char *t) { dl->AddText(font, size, ImVec2(x, cy - size * 0.5f), c, t); };
	dl->AddRectFilled(ImVec2(o.x, y0), ImVec2(o.x + W, o.y + H), IM_COL32(6, 8, 12, 215));
	float u = H / 760.0f;
	const float margin = 32 * u;
	const auto glyph = [&](const Hint &h) { return h.pad == 'L' ? width("LB  RB", 13 * u) + 16 * u : 28 * u; };
	const auto cap = [&](const char *t) { return t ? width(t, 15 * u) + 22 * u : 0.0f; };
	const auto whole = [&](const Hint &h) { return glyph(h) + 12 * u + cap(h.key) + cap(h.key2) + width(h.label, 17 * u); };
	const auto all = [&] { float t = -38 * u; for (int i = 0; i < count; i++) t += whole(hints[i]) + 38 * u; return t; };
	if (const float total = all(); total > W - margin) u *= (W - margin) / total;
	float x = o.x + (W - all()) * 0.5f;
	for (int i = 0; i < count; i++)
	{
		const Hint &h = hints[i];
		const float w = whole(h), gw = glyph(h), r = 14 * u;
		if (h.does && mouse.y >= y0 && mouse.x >= x - 8 * u && mouse.x < x + w + 8 * u)
		{
			dl->AddRectFilled(ImVec2(x - 8 * u, y0 + 6 * u), ImVec2(x + w + 8 * u, o.y + H - 6 * u), IM_COL32(70, 100, 150, 120), 6 * u);
			if (ImGui::IsMouseClicked(0)) *h.does = true;
		}
		// the pad's button: A green, B red, the d-pad as a disc with its arrows, the shoulder buttons as a pill
		const ImVec2 c(x + gw * 0.5f, cy);
		const ImU32 disc = h.pad == 'A' ? IM_COL32(60, 160, 80, 255) : h.pad == 'B' ? IM_COL32(190, 60, 60, 255) : IM_COL32(70, 78, 96, 255);
		if (h.pad == 'L')
		{
			dl->AddRectFilled(ImVec2(x, cy - r * 0.8f), ImVec2(x + gw, cy + r * 0.8f), disc, r * 0.8f);
			text(x + 8 * u, 13 * u, IM_COL32_WHITE, "LB  RB");
		}
		else dl->AddCircleFilled(c, r, disc, 24);
		if (h.pad == 'A' || h.pad == 'B') { const char t[2] = {h.pad, 0}; text(c.x - width(t, 17 * u) * 0.5f, 17 * u, IM_COL32_WHITE, t); }
		const float far_ = r * 0.72f, near_ = r * 0.18f, half = r * 0.42f;
		if (h.pad == '<')
		{
			dl->AddTriangleFilled(ImVec2(c.x - far_, cy), ImVec2(c.x - near_, cy - half), ImVec2(c.x - near_, cy + half), IM_COL32_WHITE);
			dl->AddTriangleFilled(ImVec2(c.x + far_, cy), ImVec2(c.x + near_, cy + half), ImVec2(c.x + near_, cy - half), IM_COL32_WHITE);
		}
		if (h.pad == '^')
		{
			dl->AddTriangleFilled(ImVec2(c.x, cy - far_), ImVec2(c.x + half, cy - near_), ImVec2(c.x - half, cy - near_), IM_COL32_WHITE);
			dl->AddTriangleFilled(ImVec2(c.x, cy + far_), ImVec2(c.x - half, cy + near_), ImVec2(c.x + half, cy + near_), IM_COL32_WHITE);
		}
		float kx = x + gw + 8 * u;
		for (const char *k : {h.key, h.key2})
		{
			if (!k) continue;
			const float kw = cap(k) - 6 * u;
			dl->AddRectFilled(ImVec2(kx, cy - 12.5f * u), ImVec2(kx + kw, cy + 12.5f * u), IM_COL32(38, 44, 58, 255), 4 * u);
			dl->AddRect(ImVec2(kx, cy - 12.5f * u), ImVec2(kx + kw, cy + 12.5f * u), IM_COL32(120, 135, 165, 200), 4 * u);
			text(kx + 8 * u, 15 * u, IM_COL32(225, 230, 240, 255), k);
			kx += kw + 6 * u;
		}
		text(kx + 4 * u, 17 * u, IM_COL32_WHITE, h.label);
		x += w + 38 * u;
	}
}

} // namespace console

namespace ui
{

bool Checkbox(const char *label, bool *v) { return console::on ? console::check(label, v) : ImGui::Checkbox(label, v); }

bool SliderInt(const char *label, int *v, int lo, int hi, const char *fmt, ImGuiSliderFlags flags, int step)
{
	return console::on ? console::slider(label, v, lo, hi, fmt, step) : ImGui::SliderInt(label, v, lo, hi, fmt, flags);
}

bool BeginCombo(const char *label, const char *preview) { return console::on ? console::beginList(label, preview, nullptr) : ImGui::BeginCombo(label, preview); }

void EndCombo()
{
	if (!console::on) { ImGui::EndCombo(); return; }
	ImGui::EndPopup();
	ImGui::PopID();
}

bool Combo(const char *label, int *value, const char *const *items, int count)
{
	int to = *value, step = 0;
	if (console::on ? console::beginList(label, items[*value], &step) : ImGui::BeginCombo(label, items[*value]))
	{
		for (int i = 0; i < count; ++i)
		{
			if (ImGui::Selectable(items[i], i == *value))
				to = i;
			if (i == *value && ImGui::IsWindowAppearing())
				ImGui::SetItemDefaultFocus();
		}
		EndCombo();
	}
	to = std::clamp(to + step, 0, count - 1);
	if (to == *value) return false;
	*value = to;
	return true;
}

bool Button(const char *label, const ImVec2 &size) { return console::on ? console::row(label, "") : ImGui::Button(label, size); }

bool InputText(const char *label, char *text, size_t size)
{
	if (console::on) console::field(label);
	ImGui::PushID(label);
	const char *const name = console::on ? "##field" : label;
	const bool open = console::padOpens(ImGui::GetID(name));
	bool changed = ImGui::InputText(name, text, size);
	if (console::on)
	{
		console::underCursor();
		console::g_row = ImGui::GetItemID();
	}
	changed |= console::keyboard(label, text, size, open, false);
	ImGui::PopID();
	return changed;
}

bool InputInt(const char *label, int *value)
{
	if (console::on) console::field(label);
	ImGui::PushID(label);
	const char *const name = console::on ? "##field" : label;
	const bool open = console::padOpens(ImGui::GetID(name));
	bool changed = ImGui::InputInt(name, value, 0, 0);
	if (console::on)
	{
		console::underCursor();
		console::g_row = ImGui::GetItemID();
	}
	char text[8];
	std::snprintf(text, sizeof(text), "%d", *value);
	if (console::keyboard(label, text, sizeof(text), open, true) && *text) *value = std::atoi(text), changed = true;
	ImGui::PopID();
	return changed;
}

void SeparatorText(const char *label)
{
	if (!console::on) { ImGui::SeparatorText(label); return; }
	char text[160];
	console::upper(label, text, sizeof(text));
	ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * 0.3f));
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(console::accent()));
	ImGui::SeparatorText(text);
	ImGui::PopStyleColor();
}

bool TreeNode(const char *label)
{
	if (!console::on) return ImGui::TreeNode(label);
	bool *const open = ImGui::GetStateStorage()->GetBoolRef(ImGui::GetID(label));
	if (console::row(label, *open ? "Hide" : "Show")) *open = !*open;
	if (*open) ImGui::TreePush(label);
	return *open;
}

void SameLine(float offset, float spacing)
{
	if (console::on && console::g_row && ImGui::GetItemID() == console::g_row) return;   // (a line fills the page's width)
	ImGui::SameLine(offset, spacing);
}

void Help(const char *text)
{
	if (console::on)
	{
		if ((ImGui::IsItemFocused() && GImGui->NavCursorVisible) || console::underMouse()) console::help = text;
		return;
	}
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

} // namespace ui

} // namespace td3
