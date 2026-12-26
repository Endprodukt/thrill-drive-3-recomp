// The part of the Windows interface that src/ uses, for the Linux build (this folder is on the include path there; the
// Windows build never sees it). The modules keep their one source: time, modules and text are answered by ../base.cpp,
// keys and the menu's sounds by ../host.cpp (raylib), wheels by ../input.cpp (SDL3). After the MidV Recomp's layer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <strings.h>

#define WINAPI
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define MAX_PATH 1024
#define INFINITE 0xFFFFFFFFu

using BYTE = uint8_t; using WORD = uint16_t; using SHORT = int16_t; using WCHAR = wchar_t;
using DWORD = uint32_t; using ULONG = uint32_t; using LONG = int32_t; using UINT = unsigned; using BOOL = int;
using ULONGLONG = uint64_t; using LONGLONG = int64_t;
using WPARAM = uintptr_t; using LPARAM = intptr_t; using LRESULT = intptr_t;
using HRESULT = int32_t;
using LPVOID = void *; using LPSTR = char *; using LPCSTR = const char *; using LPWSTR = wchar_t *; using LPCWSTR = const wchar_t *;
using HANDLE = void *;
typedef struct HWND__ *HWND;   // (as td3_devices.h declares it)
using HINSTANCE = struct HINSTANCE__ *; using HMODULE = HINSTANCE;
using FARPROC = void (*)();

union LARGE_INTEGER { struct { DWORD LowPart; LONG HighPart; }; LONGLONG QuadPart; };
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
struct GUID { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; };
inline bool operator==(const GUID &a, const GUID &b) { return std::memcmp(&a, &b, sizeof(GUID)) == 0; }
inline bool operator!=(const GUID &a, const GUID &b) { return !(a == b); }
using REFGUID = const GUID &; using REFIID = const GUID &;

#define LOWORD(l) (WORD(uint32_t(l) & 0xffff))
#define HIWORD(l) (WORD((uint32_t(l) >> 16) & 0xffff))
#define MAKEWORD(a, b) (WORD(((a) & 0xff) | (((b) & 0xff) << 8)))

#define S_OK 0
#define S_FALSE 1
#define E_FAIL HRESULT(0x80004005)
#define E_NOTIMPL HRESULT(0x80004001)
#define SUCCEEDED(hr) (HRESULT(hr) >= 0)
#define FAILED(hr) (HRESULT(hr) < 0)
#define ERROR_SUCCESS 0
#define ERROR_DEVICE_NOT_CONNECTED 1167

// ---- time (the counter runs at ten million a second, as Windows' does)
BOOL QueryPerformanceCounter(LARGE_INTEGER *t);
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f);
DWORD GetTickCount();
ULONGLONG GetTickCount64();
void GetLocalTime(SYSTEMTIME *t);
void Sleep(DWORD ms);

// ---- modules: SDL3 is a library of this program, its functions are found by name
HMODULE LoadLibraryA(LPCSTR path);
FARPROC GetProcAddress(HMODULE h, LPCSTR name);
BOOL FreeLibrary(HMODULE h);
inline HMODULE GetModuleHandleA(LPCSTR) { return nullptr; }
#define GetModuleHandle GetModuleHandleA
DWORD GetModuleFileNameA(HMODULE h, LPSTR out, DWORD size);   // (of the program only)
DWORD GetModuleFileNameW(HMODULE h, LPWSTR out, DWORD size);

inline BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value) { return (value ? ::setenv(name, value, 1) : ::unsetenv(name)) == 0; }

#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
DWORD GetFileAttributesW(LPCWSTR path);   // (only whether it is there)

// ---- text
#define CP_UTF8 65001
int MultiByteToWideChar(UINT cp, DWORD, LPCSTR s, int n, LPWSTR out, int size);
int WideCharToMultiByte(UINT cp, DWORD, LPCWSTR s, int n, LPSTR out, int size, LPCSTR, BOOL *);

// ---- keys (of the game's window)
SHORT GetAsyncKeyState(int vk);
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE

