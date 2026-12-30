// The Linux build's answers to the Windows calls that need no window (win32/windows.h). After the MidV Recomp
// (pc/src/platform/linux/base.cpp).
#include "win32/windows.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <dlfcn.h>
#include <sched.h>
#include <string>
#include <unistd.h>

namespace {
timespec clock_now(clockid_t which) { timespec t{}; ::clock_gettime(which, &t); return t; }
struct AtStart { AtStart() { ::signal(SIGPIPE, SIG_IGN); } } g_at_start;   // (a line that breaks while something is sent: an error, not the program's end)
}

BOOL QueryPerformanceCounter(LARGE_INTEGER *t) { const timespec n = clock_now(CLOCK_MONOTONIC); t->QuadPart = LONGLONG(n.tv_sec) * 10000000 + n.tv_nsec / 100; return TRUE; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 10000000; return TRUE; }
ULONGLONG GetTickCount64() { const timespec n = clock_now(CLOCK_MONOTONIC); return ULONGLONG(n.tv_sec) * 1000 + ULONGLONG(n.tv_nsec) / 1000000; }
DWORD GetTickCount() { return DWORD(GetTickCount64()); }
void GetLocalTime(SYSTEMTIME *t)
{
	const timespec n = clock_now(CLOCK_REALTIME);
	tm l{};
	::localtime_r(&n.tv_sec, &l);
	*t = {WORD(l.tm_year + 1900), WORD(l.tm_mon + 1), WORD(l.tm_wday), WORD(l.tm_mday), WORD(l.tm_hour), WORD(l.tm_min), WORD(l.tm_sec), WORD(n.tv_nsec / 1000000)};
}
void Sleep(DWORD ms)
{
	if (ms == 0) { ::sched_yield(); return; }
	timespec t{time_t(ms / 1000), long(ms % 1000) * 1000000};
	while (::nanosleep(&t, &t) != 0 && errno == EINTR) {}
}

// Only SDL3 is ever asked for on Linux; what else a module looks for (XInput's Home button) is not there.
HMODULE LoadLibraryA(LPCSTR path)
{
#ifdef __ANDROID__
	return path && std::strstr(path, "SDL3.dll") ? reinterpret_cast<HMODULE>(::dlopen("libSDL3.so", RTLD_NOW)) : nullptr;
#endif
	static char sdl;
	return path && std::strstr(path, "SDL3.dll") ? reinterpret_cast<HMODULE>(&sdl) : nullptr;
}
#ifdef __ANDROID__
// (the window is SDL's as well there: the pads' end must not take it along)
FARPROC GetProcAddress(HMODULE h, LPCSTR name) { return !h ? nullptr : std::strcmp(name, "SDL_Quit") == 0 ? reinterpret_cast<FARPROC>(+[] {}) : reinterpret_cast<FARPROC>(::dlsym(h, name)); }
#else
FARPROC GetProcAddress(HMODULE h, LPCSTR name) { return h ? reinterpret_cast<FARPROC>(::dlsym(RTLD_DEFAULT, name)) : nullptr; }
#endif
BOOL FreeLibrary(HMODULE) { return TRUE; }
DWORD GetModuleFileNameA(HMODULE, LPSTR out, DWORD size)
{
#ifdef __ANDROID__   // (the process is Android's own program; what lies beside this one is in the app's folder: android/native/start.cpp)
	const char *home = std::getenv("TD3_HOME");
	const std::string s = home ? std::string(home) + "/td3" : std::string();
#else
	char p[4096];
	const ssize_t n = ::readlink("/proc/self/exe", p, sizeof p - 1);
	const std::string s(p, n > 0 ? size_t(n) : 0);
#endif
	std::snprintf(out, size, "%s", s.c_str());
	return DWORD(std::min<size_t>(s.size(), size));
}
DWORD GetModuleFileNameW(HMODULE h, LPWSTR out, DWORD size)
{
	char p[4096];
	GetModuleFileNameA(h, p, sizeof p);
	const int n = MultiByteToWideChar(CP_UTF8, 0, p, -1, out, int(size));
	return n > 0 ? DWORD(n - 1) : 0;
}

DWORD GetFileAttributesW(LPCWSTR path)
{
	char p[4096];
	return WideCharToMultiByte(CP_UTF8, 0, path, -1, p, sizeof p, nullptr, nullptr) && ::access(p, F_OK) == 0 ? 0x80 : INVALID_FILE_ATTRIBUTES;
}

// ---- text (UTF-8 is what every file and every name is in here)
int MultiByteToWideChar(UINT, DWORD, LPCSTR s, int n, LPWSTR out, int size)
{
	if (n < 0) n = int(std::strlen(s)) + 1;
	int k = 0;
	for (int i = 0; i < n;)
	{
		const unsigned char c = (unsigned char)s[i];
		int more = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : 0;
		uint32_t v = more == 0 ? c : more == 1 ? c & 0x1f : more == 2 ? c & 0x0f : c & 0x07;
		for (i++; more > 0 && i < n; more--, i++) v = v << 6 | (uint32_t((unsigned char)s[i]) & 0x3f);
		if (size > 0) { if (k >= size) return 0; out[k] = wchar_t(v); }
		k++;
	}
	return k;
}
int WideCharToMultiByte(UINT, DWORD, LPCWSTR s, int n, LPSTR out, int size, LPCSTR, BOOL *)
{
	if (n < 0) n = int(std::wcslen(s)) + 1;
	int k = 0;
	for (int i = 0; i < n; i++)
	{
		const uint32_t v = uint32_t(s[i]);
		char b[4];
		int m = 0;
		if (v < 0x80) b[m++] = char(v);
		else if (v < 0x800) { b[m++] = char(0xC0 | v >> 6); b[m++] = char(0x80 | (v & 0x3f)); }
		else if (v < 0x10000) { b[m++] = char(0xE0 | v >> 12); b[m++] = char(0x80 | (v >> 6 & 0x3f)); b[m++] = char(0x80 | (v & 0x3f)); }
		else { b[m++] = char(0xF0 | v >> 18); b[m++] = char(0x80 | (v >> 12 & 0x3f)); b[m++] = char(0x80 | (v >> 6 & 0x3f)); b[m++] = char(0x80 | (v & 0x3f)); }
		if (size > 0) { if (k + m > size) return 0; std::memcpy(out + k, b, size_t(m)); }
		k += m;
	}
	return k;
}
