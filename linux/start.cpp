// The start of the Linux build without an ELF (a double click, Steam): what the launcher does on Windows. The files of the
// set-up lie in data/ beside the program, made by the Windows launcher's first start and copied over (docs/LINUX.md).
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
			const std::string text = "The game's files are not there yet: " + (data / file).string() +
				"\n\nStart the Windows version once with your files in \"roms\", then copy its folder \"data\" beside this program.";
			std::fprintf(stderr, "%s\n", text.c_str());
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Thrill Drive 3 Recomp", text.c_str(), nullptr);
			return false;
		}
	fs::create_directories(data / "save", ec);
	if (data.parent_path() != root) ::setenv("TD3_INI", (root / "thrilldrive3.ini").c_str(), 0);
	fs::current_path(elf, ec);
	if (!::isatty(1) && !std::getenv("TD3_NO_LOG") && std::freopen("run.log", "w", stdout)) ::dup2(::fileno(stdout), 2);
	return !ec;
}
