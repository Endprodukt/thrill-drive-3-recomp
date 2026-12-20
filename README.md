<p align="center"><img src="launcher/logo.png" alt="Thrill Drive 3 Recomp" width="460"></p>

# Thrill Drive 3 Recomp

**Thrill Drive 3** - Konami's arcade racer from 2005, made for the PS2-based "Python 2" board - as a native Windows
program, statically recompiled with [PS2Recomp](https://github.com/ran-j/PS2Recomp).

The game's main program is translated from MIPS (Emotion Engine) to C++ and compiled; the VU1 microprograms are
recompiled too. The original sound and file modules of the I/O processor run in PS2Recomp's interpreter. Around the
game logic are an OpenGL renderer, widescreen, wheel and pad input, force feedback and a launcher.

> **Work in progress.** Full races run at 60 pictures a second, with sound. Expect rough edges.
> You need your own MAME files - no ROMs, BIOS, keys or game data are included.

## What you need

MAME's `thrild3j` set and the Python 2 BIOS:

| File | From |
| --- | --- |
| `d44_jab_20050316.chd` | the game's hard disk (MAME keeps it in `thrild3j/`) |
| `thrild3j.zip` | dongle, hard disk ID, NVRAM |
| `kpython2.zip` | the BIOS `ps2-0190j-20030822.bin` |
| `kek.bin`, `eks.bin`, `cks.bin` | the MagicGate key files of the BIOS |

Windows 10 / 11 (64 bit), a processor with AVX2, OpenGL 3.3, an NTFS drive with about 2 GB free for the first start.

## How the first start works

The game's program on the hard disk is encrypted; on the arcade board the BIOS decrypts it while booting. This project
has no decryption code of its own. Instead the launcher runs the user's own files once in an unchanged build of
[987123879113's PCSX2 fork](https://github.com/987123879113/pcsx2), hidden on a desktop of its own and without access to
the network, and copies the program and its three IOP modules out of the emulator's memory once their checksums match.
This takes about a minute; afterwards only the recompiled program runs.

## Features

- Fullscreen (borderless) or window, internal resolution up to 8x
- 4:3, 16:9 and 21:9: the 3D view is widened, the displays move to the screen's edges, videos and warning screens stay 4:3
- English texts (the game's own language switch, plus replaced textures)
- Keyboard, XInput, SDL3 and DirectInput devices with free bindings, curves and calibration
- Force feedback as the arcade cabinet does it
- The arcade's first-start routine (service, calibration) runs automatically

## Building

Requirements: Visual Studio 2022 with the ClangCL toolset, CMake, Ninja, Python 3.

> **Not yet reproducible from this repository alone.** The translation step still reads files that come from the game
> and are not published here: RAM dumps of a running machine (`work/dump1`, `work/fresh`, turned into `td3.elf` by
> `tools/make_elf.py`) and the list of function boundaries (`work/elf/td3_functions.csv`). Building from the launcher's
> own `data/elf` output is planned.

1. `tools/build_ps2recomp.ps1` clones PS2Recomp at revision `ccc1655`, applies `patches/ps2recomp.patch` and builds it.
2. `tools/recompile.ps1` translates the game and builds the program, `tools/build_launcher.ps1` the launcher.
3. `tools/make_release.ps1` puts the package together (`-Public` adds `source.zip` and a zip of the package).

More in [docs/STATUS.md](docs/STATUS.md) and [docs/RESUME.md](docs/RESUME.md) (German).

## Licence and credits

The runtime is based on [PS2Recomp](https://github.com/ran-j/PS2Recomp) (GPL-3.0); this project's code is under the same
licence. Controls pages from the [MidV Recomp](https://github.com/Endprodukt/midv-recomp). Uses raylib, Dear ImGui,
rlImGui, SDL3 and FFmpeg; see `tools/make_release.ps1` for the licence texts in the package.

Thrill Drive 3 is (C) 2005 Konami. This is an unofficial fan project, not affiliated with or endorsed by Konami. The
launcher's logo and the loading picture show Konami's logo and flyer artwork.
