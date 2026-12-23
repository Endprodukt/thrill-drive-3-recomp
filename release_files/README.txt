Thrill Drive 3 Recomp for Windows
=================================

Konami's arcade game Thrill Drive 3 (2005, "Python 2" hardware) as a native Windows program. The original program was
recompiled: its code was translated to C++ and compiled. The game does not run in an emulator, and it is not a port of the
game's source. (An emulator is used once, unseen, at the first start, see "The first start" below.)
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
  Then the game starts by itself. The files in "roms" are not needed any more after that.
  Nothing has to be initialised or calibrated in the game's test menu: the game finds its settings ready.
  If it fails, data\elf\setup.log shows what PCSX2 reported. Whoever has td3.elf, cri_adxi.irx, korgivag.irx and libsd.irx
  already can put them into "roms" instead of the zip and key files.


Keys (defaults, all can be changed in the launcher under Controls)
  5 coin (two coins for a game), Enter or 1 start / view, Up or Left Ctrl accelerate, Down or Left Alt brake,
  Left / Right steer, E / Q gear up / down, B seat belt, F2 test menu, F3 or 9 service, P pause and options,
  Esc quit (Controls, Quit game: None turns it off), F11 or Alt+Enter window / fullscreen.
  Gamepad (Xbox, PlayStation, Switch): left stick steers, RT accelerates, LT brakes, RB / LB gear up / down, Back coin,
  Start start, Y seat belt, Home options.
  Wheels, pedals and shifters: bind them in the launcher under Controls. Calibration inside the game is not needed.

Force feedback
  The launcher passes the original game's forces on to the wheel. Hold the wheel at the first start: it is pulled to the
  centre, also outside a race. If it pulls outwards, tick "Invert direction" (Controls > Force feedback). The wheel check
  in the test menu goes up to full force; set the strength low before using it.
  Force model "Telemetry" (Controls > Force feedback) builds its own forces from the car instead: grip and self-centring
  by speed, drifting and loss of traction, engine and gear changes, hits from the left and right, walls, rough ground.
  Each effect has its own slider (100% as designed); outside a race the wheel clicks into small notches. Hits can
  throw the wheel with full force: start with low strength.

Lamps (outputs)
  The cabinet's lamps (START, LEFT, RIGHT) and the wheel motor for lamp tools, sent the way MAME sends them: launcher >
  Outputs, "Windows" for MameHooker, "Network" (TCP port 8000) for Hook Of The Reaper. MAME's name for the game: thrild3j.

Linked play: racing against other PCs (open for testing)
  Up to four players race each other, each on an own PC, as cabinets linked in the arcade. One PC is the host, the
  others join it. It works in the home network and over the internet.

  Before you start, on every PC:
    * the same version of this package, set up and started once alone (so that the first start is done);
    * Windows asks once whether the game and the launcher may use the network: allow it.

  The easy way: a room (home network or internet)
    1. All: start "Thrill Drive 3 Launcher.exe" and open Network / Link.
    2. Host (one of you): enter your name and click "Open a room". The launcher shows an invite code
       (like K7QF-2M9A-XP3D). Send it to the others, by chat for example ("Copy" puts it into the clipboard).
    3. The others: enter your name, type or paste the code under "Join the room" and click "Join".
       In the same home network no code is needed: click "Rooms in the local network" and pick the room.
    4. Host: wait until all are listed in the room (with their ping), then click "Start the game for everyone".
       The game now starts on all PCs at once. The guests do nothing: their game starts by itself.
    5. In the game: one player presses START and picks course and car. On the other PCs the game shows the
       GAME JOINING PERIOD: press START there within that time to join the race. Whoever does not, drives alone.
    6. After the race everyone is back at the title, and the next race starts the same way (step 5).
  The launcher gives every PC its own cabinet number and sets the rest: nothing has to be entered by hand.

  If "Open a room" cannot open the room for the internet: the launcher asks your router to let the others in, and some
  routers refuse. Then pass the port on by hand in the router (UDP 5790 and TCP 5790 to the host PC), or let another
  player be the host. In the home network this does not matter.

  By hand, without a room (for fixed cabinets that are always linked)
    1. Host PC: launcher > Network / Link, "This cabinet": "Host: the others join this PC". NETWORK ID: 1.
    2. Every other PC: "This cabinet": "Join a host". Host address: "auto" in the same home network (the game finds the host
       itself), otherwise the host PC's name or IP address. NETWORK ID: 2, 3, 4 - each PC a different one.
    3. Start the game on all PCs with PLAY, the host first; the order of the others does not matter.
    4. Race as above (step 5). These settings stay: from now on just start the games.
  Over the internet this way the host's router must pass UDP port 5790 on to the host PC.

  All PCs at once with one click: that is "Start the game for everyone" in the room. With the settings made by hand each
  PC is started on its own; a guest that starts later finds the host by itself.

  The game says over the picture what the connection does: who joined or left, who is choosing or loading, that the
  host is not reached, that the line is weak, that two PCs use the same NETWORK ID. Launcher > Network / Link >
  "In the game" turns these notices on and off (online and local network apart), shows the ping all the time, and
  evens out a weak connection. The waiting room shows each player's ping to the host.
  Tested with up to four games on one PC, also with delay and lost packets; not yet between PCs over the internet.

Picture and language
  Fullscreen or window, internal resolution up to 8x, 4:3, 16:9 and 21:9 with the displays at the screen's edges.
  English (default) or Japanese, both Konami's own texts: Home > Language.
  On a weaker PC: the game itself needs little (about two thirds of one core on a current CPU, spread over three
  threads); the graphics card carries the internal resolution. Lower it under Video > Internal resolution (1x is the
  console's picture, 2x to 3x is sharp at 1080p), or pick the "Original" preset.

Folders
  roms                 your own files of the game
  data\launcher        the launcher's background and setup.pak (PCSX2 for the first start, one file)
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
