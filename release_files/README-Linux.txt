Thrill Drive 3 Recomp for Linux and the Steam Deck
==================================================

The same program as the Windows version, with the same settings, saves and link play. Everything the two have in common
is described in README.txt.

What you need
  * A 64-bit PC with AVX2 (about 2013 or newer), a Linux with glibc 2.38 or newer (Ubuntu 24.04, Debian 13, Fedora 39 and
    what came after them; a Steam Deck with its updates installed) and a driver with Vulkan 1.3, or OpenGL 3.3.
  * The folder "data" of a Windows version that has been started once. This version cannot set the game up itself yet: the
    first start, which reads your own copy of the game, is done by the Windows launcher.

Installation
  1. Unpack the archive as a whole into a folder you may write to. It installs nothing.
  2. Copy the folder "data" of the Windows version beside the program "Thrill Drive 3". If you like, also
     "thrilldrive3.ini" (the settings) and "textures" (texture packs).
     Without the Windows version's thrilldrive3.ini the game starts with its own settings.
  3. Start "Thrill Drive 3".

Steam Deck
  1. In desktop mode (Steam button, Power, Switch to Desktop) do the three steps above, for example in your home folder.
  2. Right-click "Thrill Drive 3" and choose "Add to Steam". (Or in Steam: Games, Add a Non-Steam Game.)
  3. Back in gaming mode start it from your library, Non-Steam, with Steam's normal gamepad layout. Do not choose a Proton
     version: this is a Linux program.
  If it does not keep its speed: Video, Detail, Low, and a smaller internal resolution.

Different from Windows
  * No launcher. Every setting is in the game's own menu.
  * Video renderer: Vulkan is the default. The window is an X11 one; under Wayland and in gaming mode XWayland shows it.
  * Pads and wheels are read through SDL3. A wheel's force feedback works where its driver offers it to Linux programs.
  * Lamps: "Network" (TCP) only. MameHooker's window interface is Windows' own.
  * Messages of the last start: data/elf/run.log
