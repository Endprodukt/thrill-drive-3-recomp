<p align="center"><img src="src/td3_logo.png" alt="Thrill Drive 3 Recomp" width="460"></p>

# Thrill Drive 3 Recomp

> [!WARNING]
> **WORK IN PROGRESS.** This is an early, unfinished version. Expect bugs, crashes and missing features, and settings
> that change between versions. Bug reports are welcome under [Issues](https://github.com/Endprodukt/thrill-drive-3-recomp/issues).

Konami's 2005 arcade racer **Thrill Drive 3** as a native PC program, statically recompiled from the PS2-based
"Python 2" board with [PS2Recomp](https://github.com/ran-j/PS2Recomp).

| | |
| --- | --- |
| ![USA, evening](docs/images/usa-evening.jpg) | ![Japan](docs/images/japan.jpg) |
| ![Europe, fog](docs/images/europe-fog.jpg) | ![Europe, street lamps](docs/images/europe-lamps.jpg) |

**What it is:** the full game at 60 fps, in up to 8x resolution and real widescreen, with optional modern light and
weather effects, wheel, pedal and pad support, force feedback, HD texture packs and [linked play](docs/LINKED-PLAY.md)
for up to four PCs.

**What it is not:** an emulator, a remake, or a way to get the game. No game data, BIOS or keys are included.

## Files you need

| File | What it is |
| --- | --- |
| `d44_jab_20050316.chd` | hard disk, MAME set `thrild3j` |
| `thrild3j.zip` | dongle, disk ID and NVRAM, same set |
| `kpython2.zip` | BIOS, MAME set `kpython2` |
| `kek.bin`, `eks.bin`, `cks.bin` | key files (16, 1024 and 96 bytes), in no MAME set |

The key files can be found on the Internet Archive, among other places. Getting them is up to you: please don't ask
for files or links here.

## Install (Windows)

1. Download the package from [Releases](https://github.com/Endprodukt/thrill-drive-3-recomp/releases) and unpack it to
   a folder you can write to.
2. Put the six files into `roms`. Leave the zips packed.
3. Start `Thrill Drive 3 Launcher.exe` and press **PLAY**. The first start takes about a minute.

You need Windows 10/11 (64 bit), a processor with AVX2, OpenGL 3.3 (Vulkan 1.3 for the effects) and 2 GB on an NTFS
drive. Controls and settings are explained in the package's `README.txt`.

**Linux / Steam Deck (experimental):** the same with the Linux package: files into `roms`, start
`Thrill Drive 3 Launcher`, press **PLAY**. Not yet tested on a real Steam Deck.

**Android (in development):** there is no download; the app is built on a PC and takes the game files from the PC
version's `data` folder. See [docs/ANDROID.md](docs/ANDROID.md) (German).

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## More

[Linked play](docs/LINKED-PLAY.md) · [Building](docs/BUILDING.md) · [Status, German](docs/STATUS.md)

The first start uses a bundled, unchanged build of [987123879113's PCSX2 fork](https://github.com/987123879113/pcsx2)
once, to read the encrypted game program from your files. After that only the recompiled program runs.

GPL-3.0. Based on PS2Recomp; also uses raylib, Dear ImGui, rlImGui, SDL3, FFmpeg and parts of the
[MidV Recomp](https://github.com/Endprodukt/midv-recomp). Thrill Drive 3 is (C) 2005 Konami. This is an unofficial fan
project, not affiliated with Konami.
