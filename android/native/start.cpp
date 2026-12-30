// The start of the Android build (docs/ANDROID.md): the same folders as beside the program on a PC, in the app's own
// storage, and the log file. SetupActivity has seen to it that the game's files are there.
#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

namespace fs = std::filesystem;

bool td3LinuxStart()
{
	const char *folder = SDL_GetAndroidExternalStoragePath();
	if (!folder) folder = SDL_GetAndroidInternalStoragePath();
	if (!folder) return false;
	const fs::path root = folder, elf = root / "data/elf";
	::setenv("TD3_HOME", folder, 1);   // (linux/base.cpp: where the program is; td3_host.cpp: fonts)
	SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");   // raylib asks for text input from the start; touch.cpp opens it when needed
	std::error_code ec;
	fs::create_directories(root / "data/save", ec);
	fs::current_path(elf, ec);
	if (ec)
	{
		SDL_Log("no game files in %s", elf.c_str());
		return false;
	}
	std::error_code none;   // there is none at the first start
	fs::rename("run.log", "run.previous.log", none);
	if (std::freopen("run.log", "w", stdout))
	{
		::dup2(::fileno(stdout), 2);
		::setvbuf(stdout, nullptr, _IOLBF, 0);
	}
	return true;
}
