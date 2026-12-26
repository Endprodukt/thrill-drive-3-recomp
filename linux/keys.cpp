// Windows' key numbers for the two windows of the Linux build, the game's (host.cpp) and the launcher's
// (launcher/window.cpp). down(key): whether the key with raylib's number, which is GLFW's too, is held.
#include "raylib.h"

#include <map>

bool td3KeyHeld(int vk, bool (*down)(int key))
{
	static const std::map<int, int> keys = [] {
		std::map<int, int> k = {
			{0x08, KEY_BACKSPACE}, {0x09, KEY_TAB}, {0x0D, KEY_ENTER}, {0x13, KEY_PAUSE}, {0x14, KEY_CAPS_LOCK}, {0x1B, KEY_ESCAPE}, {0x20, KEY_SPACE},
			{0x21, KEY_PAGE_UP}, {0x22, KEY_PAGE_DOWN}, {0x23, KEY_END}, {0x24, KEY_HOME}, {0x25, KEY_LEFT}, {0x26, KEY_UP}, {0x27, KEY_RIGHT}, {0x28, KEY_DOWN},
			{0x2C, KEY_PRINT_SCREEN}, {0x2D, KEY_INSERT}, {0x2E, KEY_DELETE}, {0x6A, KEY_KP_MULTIPLY}, {0x6B, KEY_KP_ADD}, {0x6D, KEY_KP_SUBTRACT}, {0x6E, KEY_KP_DECIMAL},
			{0x6F, KEY_KP_DIVIDE}, {0xA0, KEY_LEFT_SHIFT}, {0xA1, KEY_RIGHT_SHIFT}, {0xA2, KEY_LEFT_CONTROL}, {0xA3, KEY_RIGHT_CONTROL}, {0xA4, KEY_LEFT_ALT},
			{0xA5, KEY_RIGHT_ALT}, {0xBA, KEY_SEMICOLON}, {0xBB, KEY_EQUAL}, {0xBC, KEY_COMMA}, {0xBD, KEY_MINUS}, {0xBE, KEY_PERIOD}, {0xBF, KEY_SLASH}, {0xC0, KEY_GRAVE},
			{0xDB, KEY_LEFT_BRACKET}, {0xDC, KEY_BACKSLASH}, {0xDD, KEY_RIGHT_BRACKET}, {0xDE, KEY_APOSTROPHE}};
		for (int i = 0; i < 26; i++) k['A' + i] = KEY_A + i;
		for (int i = 0; i < 10; i++) { k['0' + i] = KEY_ZERO + i; k[0x60 + i] = KEY_KP_0 + i; }
		for (int i = 0; i < 12; i++) k[0x70 + i] = KEY_F1 + i;
		return k;
	}();
	bool on = false;
	if (vk == 0x10) on = down(KEY_LEFT_SHIFT) || down(KEY_RIGHT_SHIFT);
	else if (vk == 0x11) on = down(KEY_LEFT_CONTROL) || down(KEY_RIGHT_CONTROL);
	else if (vk == 0x12) on = down(KEY_LEFT_ALT) || down(KEY_RIGHT_ALT);
	else if (const auto k = keys.find(vk); k != keys.end()) on = down(k->second);
	return on;
}
