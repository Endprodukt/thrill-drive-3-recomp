# Linux und Steam Deck

Dasselbe Programm wie unter Windows. Fenster, OpenGL und Ton macht raylib, Vulkan zeichnet in ein eigenes X11-Fenster im
Spielfenster; was die Module von Windows brauchen, steht im Ordner `linux/`.

| Teil | Wo |
|---|---|
| Windows-Aufrufe der Module (Zeit, Text, Sockets, DirectInput über SDL3, HTTP über libcurl, Tasten, Menütöne) | `linux/*.cpp`, `linux/win32/*.h` |
| Start ohne Launcher (geht nach `data/elf`, meldet fehlende Dateien) | `linux/start.cpp`, aufgerufen in PS2Recomps `main.cpp` |
| Vulkan-Fenster | PS2Recomp `src/lib/gs/gs_hd_surface_x11.cpp` |
| Bildschirme und Fensterarten | PS2Recomp `src/lib/ps2_host_video_glfw.cpp` |
| Schriften (statt Segoe UI) | `third_party/fonts` |

## Bauen

Unter Linux oder WSL 2 (Ubuntu 24.04) mit clang 18, cmake, ninja, rsync und den X11-/GL-Entwicklungspaketen. Der erzeugte
C++-Code und PS2Recomp müssen vom Windows-Bau schon da sein.

    tools/linux/build.sh <Zutaten> [Bauordner] [Aufträge]
    tools/linux/package.sh <Zutaten> <Zielordner> [Bauordner]

`<Zutaten>` ist ein Ordner mit
- `include/`: SDL3 (`third_party/SDL3/include`), `webp/`, `vulkan/` und `vk_video/` aus dem Vulkan-SDK
- `lib/`: `libSDL3.so.0` (selbst gebaut), `libwebp.so.7`, `libsharpyuv.so.0`, `libvulkan.so.1` (nur zum Binden, nicht im Paket)
- `shaders/`: die `.inc`-Dateien des Windows-Baus (`out/ninja/ps2xRuntime/shaders`)

## Worauf zu achten ist

- **Strukturen nie mit `memcmp` vergleichen.** Die Füllbytes zwischen den Feldern sind unter Linux nicht gleich. So wurde
  anfangs jedes Dreieck ein eigener Zeichenbefehl, und die Auswahl lief mit 2 Bildern/s. Jetzt `sameDrawState` (gs_types.h).
- WSL hat für Vulkan nur `llvmpipe` (die CPU). Die Geschwindigkeit dort sagt nichts über ein Steam Deck.
  OpenGL über die Grafikkarte: `GALLIUM_DRIVER=d3d12 LD_LIBRARY_PATH=/usr/lib/wsl/lib`.

## Grenzen

- Die Ersteinrichtung liest das Spiel mit einem Windows-Programm. Unter Linux wird deshalb der fertige Ordner `data` der
  Windows-Version danebengelegt. Der Launcher selbst ist nicht übertragen.
- FFmpeg ist aus (`PS2X_ENABLE_FFMPEG`): Das Spiel hat keine Filmdateien, der Vorspann besteht aus Texturen.
