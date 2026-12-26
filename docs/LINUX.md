# Linux und Steam Deck

Dasselbe Programm wie unter Windows. Fenster, OpenGL und Ton macht raylib, Vulkan zeichnet in ein eigenes X11-Fenster im
Spielfenster; was die Module von Windows brauchen, steht im Ordner `linux/`.

| Teil | Wo |
|---|---|
| Windows-Aufrufe der Module (Zeit, Text, Sockets, DirectInput über SDL3, HTTP über libcurl, Tasten, Menütöne) | `linux/*.cpp`, `linux/win32/*.h` |
| Start ohne Launcher (geht nach `data/elf`; fehlt die Einrichtung, startet er den Launcher mit `-play`) | `linux/start.cpp`, aufgerufen in PS2Recomps `main.cpp` |
| Launcher: `launcher/*.cpp` wie unter Windows (`#ifdef _WIN32`), Fenster und Dialog auf raylibs GLFW und SDL3 | `linux/launcher/` |
| Ersteinrichtung: Auslesen des laufenden Spiels aus dem PCSX2-Fork | `launcher/readout.cpp` (Klasse `Emulator`), `tools/linux/make_setup_pak.sh`, `tools/linux/stand_ins.c` |
| Vulkan-Fenster | PS2Recomp `src/lib/gs/gs_hd_surface_x11.cpp` |
| Bildschirme und Fensterarten | PS2Recomp `src/lib/ps2_host_video_glfw.cpp` |
| Schriften (statt Segoe UI) | `third_party/fonts` |

## Bauen

Unter Linux oder WSL 2 (Ubuntu 24.04) mit clang 18, cmake, ninja, rsync und den X11-/GL-Entwicklungspaketen. Der erzeugte
C++-Code und PS2Recomp müssen vom Windows-Bau schon da sein.

    tools/linux/build.sh <Zutaten> [Bauordner] [Aufträge]
    tools/linux/package.sh <Zutaten> <Zielordner> [Bauordner]

`build.sh` baut Spiel und Launcher. `package.sh` braucht dazu `emu/dl/PCSX2-linux-QT-x64-AVX2-sha.b6fb42b.zip` (Release
`release-b6fb42b` von github.com/987123879113/pcsx2) und macht daraus `data/launcher/setup-linux.pak`.

`<Zutaten>` ist ein Ordner mit
- `include/`: SDL3 (`third_party/SDL3/include`), `webp/`, `vulkan/` und `vk_video/` aus dem Vulkan-SDK
- `lib/`: `libSDL3.so.0` (selbst gebaut), `libwebp.so.7`, `libsharpyuv.so.0`, `libvulkan.so.1` (nur zum Binden, nicht im Paket)
- `shaders/`: die `.inc`-Dateien des Windows-Baus (`out/ninja/ps2xRuntime/shaders`)

## Worauf zu achten ist

- **Strukturen nie mit `memcmp` vergleichen.** Die Füllbytes zwischen den Feldern sind unter Linux nicht gleich. So wurde
  anfangs jedes Dreieck ein eigener Zeichenbefehl, und die Auswahl lief mit 2 Bildern/s. Jetzt `sameDrawState` (gs_types.h).
- WSL hat für Vulkan nur `llvmpipe` (die CPU). Die Geschwindigkeit dort sagt nichts über ein Steam Deck.
  OpenGL über die Grafikkarte: `GALLIUM_DRIVER=d3d12 LD_LIBRARY_PATH=/usr/lib/wsl/lib`.

## Ersteinrichtung

- Der Fork braucht ein echtes X11-Fenster (Qts Plugin `offscreen` reicht ihm nicht). `stand_ins.so` wird vorgeladen und
  verhindert, dass es erscheint; dieselbe Datei ersetzt `libusb` und `libOpenGL`, die nicht jedes System hat.
- Arbeitsspeicher: ein gemeinsamer Bereich `/dev/shm/pcsx2_<pid>`, EE ab 0, IOP ab 64 MB. Er zerfällt in
  `/proc/<pid>/maps` in viele Zeilen. Gelesen wird mit `process_vm_readv`; die Maschine wird dafür kurz angehalten.
- Unter Volllast stürzt der Fork manchmal gleich beim Start ab; der Launcher startet ihn dann neu (bis zu zehnmal).
- Alle Pfade an den Fork müssen vollständig sein, sonst sucht er sie in seinem eigenen Ordner.

## Grenzen

- Auf einem echten Steam Deck und mit einer Grafikkarte unter Linux ist nichts davon geprüft.
- Der Dateidialog braucht das Portal des Desktops oder `zenity`; ohne beides sagt der Launcher, dass die Dateien nach
  `roms` gehören.
- FFmpeg ist aus (`PS2X_ENABLE_FFMPEG`): Das Spiel hat keine Filmdateien, der Vorspann besteht aus Texturen.
