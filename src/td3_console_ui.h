// The settings pages the way console games show them (from the MidV Recomp's Big Picture): one setting to a line, its
// name on the left, its value on the right, the line under the cursor lit; up / down move, left / right change the
// value, accept opens a list, back leaves. The pages (td3_menu.cpp, td3_controls_page.cpp) stay one code for the
// launcher and the game: their widgets come through `ui`, which draws such lines while console::on is set (the game's
// menu) and ImGui's own otherwise (the launcher's window).
#pragma once

#include "imgui.h"

#include <string>

namespace td3
{

namespace console
{
extern bool on;
extern std::string help;        // the explanation of the line under the cursor, shown beside the panel
extern ImFont *head;            // the titles and the list of pages: heavy and slanted
extern float headSize;          // the titles' size in pixels

ImU32 color(int r, int g, int b, float a = 1.0f);
ImU32 accent(float a = 1.0f);

// The menu's sounds, made here (nothing of the game's). Move: the cursor on another line. Value: a setting changed.
enum class Sound { Move, Value, Select, Back, Open, Count };
void setSound(int volume);      // percent of the game's volume; 0: silent
void play(Sound sound);

// Around everything drawn in a picture. idle: no list or field is open. A cursor that got lost (a list closed, its line
// gone) returns to its line; endFrame() false: there is none, put it on the page's first.
void beginFrame();
bool endFrame(bool idle);

// Lines of the panel's own: a page or something the menu does; true: accepted. opens: with the arrow of a page.
bool entry(const char *label, bool opens);
// A line with a text on the right; true: accepted. The caller opens what belongs to it.
bool row(const char *label, const char *value, bool active = false);
// The same with a list behind it: true while the list is open, then Selectables and ui::EndCombo().
bool list(const char *label, const char *value);
// A page's parts side by side: left / right on the strip, LB / RB or Q / E from anywhere on the page. True: another one.
bool tabs(const char *const *names, int count, int &current);

struct Hint { char pad; const char *key, *key2, *label; bool *does; };   // pad: 'A' 'B', '^' up / down, '<' left / right, 'L' LB RB
float barHeight();
void bar(ImDrawList *dl, const Hint *hints, int count);
}

namespace ui
{
bool Checkbox(const char *label, bool *v);
// step: what one press of left / right adds in the game's menu
bool SliderInt(const char *label, int *v, int lo, int hi, const char *fmt = "%d", ImGuiSliderFlags flags = 0, int step = 1);
bool BeginCombo(const char *label, const char *preview);
void EndCombo();
bool Combo(const char *label, int *value, const char *const *items, int count);
bool Button(const char *label, const ImVec2 &size = ImVec2(0, 0));
// Text fields: accept on a pad opens a keyboard on the screen, in the launcher too
bool InputText(const char *label, char *text, size_t size);
bool InputInt(const char *label, int *value);
bool TreeNode(const char *label);   // then ImGui::TreePop()
void SeparatorText(const char *label);
void SameLine(float offset = 0.0f, float spacing = -1.0f);
void Help(const char *text);     // of the widget before it: behind a "(?)", in the game's menu beside the panel
}

}
