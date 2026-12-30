# Building

Requirements: Visual Studio 2022 with the ClangCL toolset, CMake, Ninja, Python 3.

> **Not yet reproducible from this repository alone.** The translation step still reads files that come from the game
> and are not published here: RAM dumps of a running machine (`work/dump1`, `work/fresh`, turned into `td3.elf` by
> `tools/make_elf.py`) and the list of function boundaries (`work/elf/td3_functions.csv`). Building from the launcher's
> own `data/elf` output is planned.

1. `tools/build_ps2recomp.ps1` clones PS2Recomp at revision `ccc1655`, applies `patches/ps2recomp.patch` and builds it.
   The Vulkan renderer is included when the Vulkan SDK (1.3 or newer) is installed.
2. `tools/recompile.ps1` translates the game and builds the program, `tools/build_launcher.ps1` the launcher.
3. `tools/make_release.ps1` puts the package together (`-Public` adds `source.zip` and a zip of the package).

Linux: [LINUX.md](LINUX.md). Android: [ANDROID.md](ANDROID.md). More in [STATUS.md](STATUS.md) and [RESUME.md](RESUME.md) (all German).
