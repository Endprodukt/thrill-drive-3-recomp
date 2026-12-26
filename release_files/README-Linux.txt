Thrill Drive 3 Recomp for Linux and the Steam Deck
==================================================

The same program as the Windows version, with the same settings, saves and link play. Everything the two have in common
is described in README.txt.

What you need
  * A 64-bit PC with AVX2 (about 2013 or newer), a Linux with glibc 2.38 or newer (Ubuntu 24.04, Debian 13, Fedora 39 and
    what came after them; a Steam Deck with its updates installed) and a driver with Vulkan 1.3, or OpenGL 3.3.
  * About 2 GB free for the first start, on a Linux file system such as ext4 or btrfs; afterwards the game takes about 1 GB.
  * Your own copy of the game: the six files listed in README.txt. No Windows PC is needed.

Installation
  1. Unpack the archive as a whole into a folder you may write to. It installs nothing.
  2. Put the six files into the folder "roms". Leave the .zip files packed.
  3. Start "Thrill Drive 3 Launcher" and press PLAY. The first start takes about a minute, behind a loading screen, and
     happens only once. If a file is missing, the Home page names it.
  "Thrill Drive 3" starts the game directly; as long as it is not set up, it opens the launcher.
  A folder "data" that the Windows version has already set up can be copied over instead, with "thrilldrive3.ini" (the
  settings) and "textures" (texture packs) if you like.

Steam Deck
  1. In desktop mode (Steam button, Power, Switch to Desktop) do the three steps above, for example in your home folder.
  2. Right-click "Thrill Drive 3" and choose "Add to Steam". (Or in Steam: Games, Add a Non-Steam Game.)
  3. Back in gaming mode start it from your library, Non-Steam, with Steam's normal gamepad layout. Do not choose a Proton
     version: this is a Linux program.
  If it does not keep its speed: Video, Detail, Low, and a smaller internal resolution.

Different from Windows
  * The launcher's window looks the same but for the font.
  * Video renderer: Vulkan is the default. The window is an X11 one; under Wayland and in gaming mode XWayland shows it.
  * Pads and wheels are read through SDL3. A wheel's force feedback works where its driver offers it to Linux programs.
  * Lamps: "Network" (TCP) only. MameHooker's window interface is Windows' own.
  * Messages of the last start: data/elf/run.log
