// The launcher's window under Linux (launcher/main.cpp), on the GLFW inside raylib like the game's own, so that both name
// the monitors alike; and the few Windows calls that only the launcher makes.
#pragma once

#include "win32/windows.h"

#include <cwctype>
#include <filesystem>
#include <string>

struct RECT { LONG left, top, right, bottom; };
BOOL GetClientRect(HWND window, RECT *r);

// ---- the command line, as Windows gives it
LPCWSTR GetCommandLineW();
wchar_t **CommandLineToArgvW(LPCWSTR line, int *count);

// ---- wide names beside paths, which are UTF-8 here
const wchar_t *_wgetenv(const wchar_t *name);
inline FILE *_wfopen(const char *path, const wchar_t *) { return std::fopen(path, "rb"); }   // (only reads)
inline int _wcsicmp(const char *a, const wchar_t *b) { const std::string t = std::filesystem::path(b).string(); return ::strcasecmp(a, t.c_str()); }
inline int _wcsicmp(const char *a, const char *b) { return ::strcasecmp(a, b); }
inline BOOL SetEnvironmentVariableW(const wchar_t *name, const char *value) { return SetEnvironmentVariableA(std::filesystem::path(name).c_str(), value); }

namespace launcher
{
	// before the first window; the screen's scale
	float startWindows();
	HWND openWindow(const char *title, int width, int height, bool visible);
	// the window's side of ImGui, after its context
	void startMenu(HWND window);
	// the window's news and ImGui's side of a new picture; false: the window was closed
	bool newFrame(HWND window);
	bool foreground(HWND window);
	void show(HWND window);
	void closeWindow(HWND window);   // (with ImGui's context)

	// the desktop's own dialog; empty: nothing was chosen
	std::filesystem::path chooseFile(const char *name, const char *ending);
	// turns this process into the program, its output in the file log; comes back only when that fails
	// stay: the launcher goes on beside the program (a public room's line runs through it); waitForGame() then waits for its end
	bool start(const std::filesystem::path &program, const char *argument, const std::filesystem::path &folder, const std::filesystem::path &log, bool stay = false);
	void waitForGame();
}
