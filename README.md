<p align="center"><img src="launcher/logo.png" alt="Thrill Drive 3 Recomp" width="460"></p>

# Thrill Drive 3 Recomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Thrill Drive 3** - Konami's arcade racer from 2005, made for the PS2-based "Python 2" board - as a native Windows
program, statically recompiled with [PS2Recomp](https://github.com/ran-j/PS2Recomp).

The game's main program is translated from MIPS (Emotion Engine) to C++ and compiled; the VU1 microprograms are
recompiled too. The original sound and file modules of the I/O processor run in PS2Recomp's interpreter. Around the
game logic are OpenGL and Vulkan renderers (the latter with optional lighting, bloom, shadows, reflections, speed blur, drops on the windscreen with wipers, ground mist, sun glare and rays, sparks and debris in crashes, in four detail levels the game can pick by measuring the computer), widescreen, wheel and pad input, force feedback and a launcher.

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

Windows 10 / 11 (64 bit), a processor with AVX2, OpenGL 3.3 (Vulkan 1.3 for the optional Vulkan renderer), an NTFS drive with about 2 GB free for the first start.

## How the first start works

The game's program on the hard disk is encrypted; on the arcade board the BIOS decrypts it while booting. This project
has no decryption code of its own. Instead the launcher runs the user's own files once in an unchanged build of
[987123879113's PCSX2 fork](https://github.com/987123879113/pcsx2), hidden on a desktop of its own and without access to
the network, and copies the program and its three IOP modules out of the emulator's memory once their checksums match.
This takes about a minute; afterwards only the recompiled program runs. The fork ships as one file
(`data\launcher\setup.pak`, only the files this run needs) that the launcher unpacks for the run and removes again.

The three IOP modules (sound and file drivers) are translated to C++ ahead of time as well (`tools/iop_recomp.py`),
checked block by block against the interpreter.

## Features

- Fullscreen (borderless) or window, internal resolution up to 8x
- 4:3, 16:9 and 21:9: the 3D view is widened, the displays move to the screen's edges, videos and warning screens stay 4:3
- English texts (the game's own language switch, plus replaced textures)
- Keyboard, XInput, SDL3 and DirectInput devices with free bindings, curves and calibration
- Force feedback as the arcade cabinet does it
- Sound as the chip makes it: Gaussian interpolation, noise, pitch modulation and reverb
- HD texture packs (PNG, WebP or BC7 in DDS, loose or zipped) and texture export, see `README.txt` in the package
- Linked play for up to four PCs, in the home network or over the internet (see below)
- The arcade's first-start routine (service, calibration) runs automatically

## Linked play: racing against other PCs

Up to four players race each other, each on an own PC, as cabinets linked in the arcade. One PC is the host, the others
join it. It works in the home network and over the internet. (Open for testing: tried with up to four games on one PC,
also with delay and lost packets; not yet between PCs over the internet.)

**Before you start, on every PC**

- the same version of the package, set up and started once alone (so that the first start is done);
- Windows asks once whether the game and the launcher may use the network: allow it.

### The easy way: a room (home network or internet)

1. **All:** start `Thrill Drive 3 Launcher.exe` and open **Network / Link**.
2. **Host (one of you):** enter your name and click **Open a room**. The launcher shows an invite code
   (like `K7QF-2M9A-XP3D`). Send it to the others, by chat for example (**Copy** puts it into the clipboard).
3. **The others:** enter your name, type or paste the code under **Join the room** and click **Join**.
   In the same home network no code is needed: click **Rooms in the local network** and pick the room.
4. **Host:** wait until all are listed in the room (with their ping), then click **Start the game for everyone**.
   The game now starts on all PCs at once. The guests do nothing: their game starts by itself.
5. **In the game:** one player presses START and picks course and car. On the other PCs the game shows the
   GAME JOINING PERIOD: press START there within that time to join the race. Whoever does not, drives alone.
6. After the race everyone is back at the title, and the next race starts the same way (step 5).

The launcher gives every PC its own cabinet number and sets the rest: nothing has to be entered by hand.

If **Open a room** cannot open the room for the internet: the launcher asks your router to let the others in, and some
routers refuse. Then pass the port on by hand in the router (UDP 5790 and TCP 5790 to the host PC), or let another
player be the host. In the home network this does not matter.

### By hand, without a room (for fixed cabinets that are always linked)

1. **Host PC:** launcher > **Network / Link**, "This cabinet": **Host: the others join this PC**. NETWORK ID: 1.
2. **Every other PC:** "This cabinet": **Join a host**. Host address: `auto` in the same home network (the game finds
   the host itself), otherwise the host PC's name or IP address. NETWORK ID: 2, 3, 4 - each PC a different one.
3. Start the game on all PCs with PLAY, the host first; the order of the others does not matter.
4. Race as above (step 5). These settings stay: from now on just start the games.

Over the internet this way the host's router must pass UDP port 5790 on to the host PC.

### Starting all PCs at once

That is **Start the game for everyone** in the room. With the settings made by hand each PC is started on its own; a
guest that starts later finds the host by itself.

### In the game

The game says over the picture what the connection does: who joined or left, who is choosing or loading, that the host
is not reached, that the line is weak, that two PCs use the same NETWORK ID. Launcher > Network / Link > "In the game"
turns these notices on and off (online and local network apart), shows the ping all the time, and evens out a weak
connection. The waiting room shows each player's ping to the host.

## Building

Requirements: Visual Studio 2022 with the ClangCL toolset, CMake, Ninja, Python 3.

> **Not yet reproducible from this repository alone.** The translation step still reads files that come from the game
> and are not published here: RAM dumps of a running machine (`work/dump1`, `work/fresh`, turned into `td3.elf` by
> `tools/make_elf.py`) and the list of function boundaries (`work/elf/td3_functions.csv`). Building from the launcher's
> own `data/elf` output is planned.

1. `tools/build_ps2recomp.ps1` clones PS2Recomp at revision `ccc1655`, applies `patches/ps2recomp.patch` and builds it.
   The Vulkan renderer is included when the Vulkan SDK (1.3 or newer) is installed.
2. `tools/recompile.ps1` translates the game and builds the program, `tools/build_launcher.ps1` the launcher.
3. `tools/make_release.ps1` puts the package together (`-Public` adds `source.zip` and a zip of the package).

More in [docs/STATUS.md](docs/STATUS.md) and [docs/RESUME.md](docs/RESUME.md) (German).

## Licence and credits

The runtime is based on [PS2Recomp](https://github.com/ran-j/PS2Recomp) (GPL-3.0); this project's code is under the same
licence. Controls pages from the [MidV Recomp](https://github.com/Endprodukt/midv-recomp). Uses raylib, Dear ImGui,
rlImGui, SDL3 and FFmpeg; see `tools/make_release.ps1` for the licence texts in the package.

Thrill Drive 3 is (C) 2005 Konami. This is an unofficial fan project, not affiliated with or endorsed by Konami. The
launcher's logo and the loading picture show Konami's logo and flyer artwork.
