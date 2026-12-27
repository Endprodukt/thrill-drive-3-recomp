// The start of the Linux build without an ELF (a double click, Steam): what the launcher does on Windows. As long as
// the set-up has not been done, the launcher is started in its place (docs/LINUX.md).
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

namespace fs = std::filesystem;

bool td3LinuxStart()
{
	std::error_code ec;
	const fs::path root = fs::read_symlink("/proc/self/exe", ec).parent_path();
	const char *given = std::getenv("RECOMPLAUNCHER_DATA");
	const fs::path data = given && *given ? fs::path(given) : root / "data", elf = data / "elf";
	for (const char *file : {"elf/td3.elf", "elf/iop/cri_adxi.irx", "elf/iop/korgivag.irx", "elf/iop/libsd.irx", "game"})
		if (!fs::exists(data / file, ec))
		{
			// the first start: the launcher sets the game up and starts it
			const fs::path launcher = root / "Thrill Drive 3 Launcher";
			::execl(launcher.c_str(), launcher.c_str(), "-play", nullptr);
			const std::string text = "The game's files are not there yet, and the launcher that sets them up could not be started: " + launcher.string() +
				"\n\nUnpack the whole package.";
			std::fprintf(stderr, "%s\n", text.c_str());
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Thrill Drive 3 Recomp", text.c_str(), nullptr);
			return false;
		}
	fs::create_directories(data / "save", ec);
	if (data.parent_path() != root) ::setenv("TD3_INI", (root / "thrilldrive3.ini").c_str(), 0);
	fs::current_path(elf, ec);
	if (!::isatty(1) && !std::getenv("TD3_NO_LOG"))
	{
		std::error_code none; // there is none at the first start
		fs::rename("run.log", "run.previous.log", none);
		if (std::freopen("run.log", "w", stdout)) ::dup2(::fileno(stdout), 2);
	}
	return !ec;
}
