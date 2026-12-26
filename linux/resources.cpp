// The pictures inside the program, which src/td3_icon.rc puts into the Windows build (the path comes from CMake).
#include "td3_settings.h"

#include <cwchar>

#define PICTURE(name, file) \
	asm(".section .rodata\n.balign 16\ntd3_" #name ":\n.incbin \"" TD3_SRC_DIR "/" file "\"\ntd3_" #name "_end:\n.previous"); \
	extern "C" const uint8_t td3_##name[], td3_##name##_end[];
PICTURE(loading, "td3_loading.png")
PICTURE(logo, "td3_logo.png")

std::span<const uint8_t> td3::exeResource(const wchar_t *name)
{
	if (std::wcscmp(name, L"LOADING") == 0) return {td3_loading, td3_loading_end};
	if (std::wcscmp(name, L"LOGO") == 0) return {td3_logo, td3_logo_end};
	return {};
}
