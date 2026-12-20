Thrill Drive 3 Recomp for Windows
=================================

Konami's arcade game Thrill Drive 3 (2005, "Python 2" hardware) as a native Windows program. The original program was
recompiled: its code was translated to C++ and compiled. The game does not run in an emulator, and it is not a port of the
game's source. (The folder "emulator" is used once, at the first start, see "The first start" below.)
The game itself - graphics, sound, tracks, program files - is NOT part of this package.


What you need
  * Windows 10 or 11 (64 bit), a processor with AVX2 (about 2013 or newer), a graphics card with OpenGL 3.3.
  * An NTFS drive with about 2 GB free for the first start; afterwards the game takes about 1 GB.
  * Your own copy of the game, as these files:

      d44_jab_20050316.chd      the game's hard disk, 262,875,123 bytes (MAME's set thrild3j, version D44:J:A)
      thrild3j.zip              dongle, disk ID and NVRAM of the same set
      kpython2.zip              the machine's BIOS, MAME's set kpython2
      kek.bin, eks.bin, cks.bin the key files for the Python 2's encryption (16, 1024 and 96 bytes)

    None of them is part of this package. The three key files are in no MAME set either; you must have them yourself.


Installation
  1. Unpack the package into a folder you may write to (not "Program Files").
  2. Put the files above into the folder "roms". Leave the .zip files packed; subfolders are fine.
  3. Start "Thrill Drive 3 Launcher.exe" and press PLAY. If a file is missing, the Home page names it.


The first start
  It takes about a minute, behind a loading screen, and happens only once. The launcher unpacks the game data from the disk
  image. The game's program is encrypted on the disk, so the launcher then lets your machine files start up once, unseen,
  in the bundled PCSX2 (a fork for the Python 2 hardware), reads the running program from its memory and closes it again.
  Then the game starts by itself. The files in "roms" and the folder "emulator" are not needed any more after that.
  Nothing has to be initialised or calibrated in the game's test menu: the game finds its settings ready.
  If it fails, data\elf\setup.log shows what PCSX2 reported. Whoever has td3.elf, cri_adxi.irx, korgivag.irx and libsd.irx
  already can put them into "roms" instead of the zip and key files.


Keys (defaults, all can be changed in the launcher under Controls)
  5 coin (two coins for a game), Enter start / view, Up accelerate, Down brake, Left / Right steer, E / Q gear up / down,
  B seat belt, F2 test menu, F3 service, Esc options, F11 or Alt+Enter window / fullscreen.
  Gamepad (Xbox, PlayStation, Switch): left stick steers, RT accelerates, LT brakes, RB / LB gear up / down, Back coin,
  Start start, Y seat belt, Home options.
  Wheels, pedals and shifters: bind them in the launcher under Controls. Calibration inside the game is not needed.

Force feedback
  The launcher passes the original game's forces on to the wheel. Hold the wheel at the first start: it is pulled to the
  centre, also outside a race. If it pulls outwards, tick "Invert direction" (Controls > Force feedback). The wheel check
  in the test menu goes up to full force; set the strength low before using it.

Picture and language
  Fullscreen or window, internal resolution up to 8x, 4:3, 16:9 and 21:9 with the displays at the screen's edges.
  English (default) or Japanese, both Konami's own texts: Home > Language.

Folders
  roms                 your own files of the game
  emulator             PCSX2 for the first start
  data\game            the unpacked game data
  data\elf             program files; run.log holds the messages of the last start
  data\save            settings of the test menu and best lists
  thrilldrive3.ini     settings

Known limitations
  * Only the Japan track has been driven to the end so far.
  * Gamepads have not been tested with real devices yet.
  * Force feedback: the speed of the vibration is an estimate. The seat belt motor is not supported.

Credits and licences: LICENSES.txt.
This is a fan project and is not affiliated with or endorsed by Konami or Sony.
