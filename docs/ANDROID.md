# Android

Dasselbe Programm wie unter Windows und Linux, als App. SDL3 stellt Fenster, Ton, Pads und Touchscreen, gezeichnet wird mit
OpenGL ES 3. Die Module des Spiels (`src/`) sind dieselben, die Windows-Aufrufe beantwortet wie unter Linux `linux/`.

| Teil | Wo |
|---|---|
| Gradle-Projekt, Manifest | `android/`, `android/app/` |
| Erster Bildschirm: sind die Spieldaten da? Sonst Ordner wählen und kopieren | `SetupActivity.java` |
| Das Spiel (SDLs Activity mit unserer Bibliothek) | `GameActivity.java` |
| Start (Ordner, `run.log`), Fenster, Touch-Steuerung | `android/native/*.cpp` |
| raylib auf SDL3, ImGui, rlImGui, libwebp | `android/native/deps.cmake` (holt CMake beim Bauen) |
| Module und Bauangaben | `android/native/runner.cmake` |
| Renderer für OpenGL ES (`PS2X_GLES`) | PS2Recomp `src/lib/gs/gs_hd_renderer.cpp` |

## Bauen

Gebaut wird dort, wo auch die Windows-Fassung entsteht: Der erzeugte C++-Code (`work/elf/cpp`) liegt nicht im Repository.
**Eine fertige App enthält dieses übersetzte Programm und gehört wie der Code nicht ungeprüft veröffentlicht.**

1. Android Studio installieren, im SDK-Manager NDK `28.2.13676358`, CMake `3.22.1` und die Plattform 34 (fehlt etwas davon,
   holt Gradle es selbst, wenn die Lizenzen bestätigt sind).
2. PS2Recomp auf den Stand des Patches bringen, in Git Bash: `sh tools/update_ps2recomp.sh`. Eigene Änderungen dort bleiben
   als `git stash` erhalten.
3. `tools/recompile.ps1` muss gelaufen sein (nach Schritt 2 genügt `-SkipTranslate`).
4. `tools\build_android.ps1` (mit `-Install` gleich per USB aufs Gerät). Ergebnis: `work/Thrill-Drive-3-Recomp.apk`.

Unter Linux oder WSL: `ANDROID_HOME=<SDK> tools/android/build.sh`.

Ohne eigenen Schlüssel trägt die App den Testschlüssel des SDK. Eigener: `TD3_KEYSTORE`, `TD3_KEYSTORE_PASSWORD`, `TD3_KEY_ALIAS`.

## Aufs Gerät

Android 9 oder neuer, 64 Bit (`arm64-v8a`), OpenGL ES 3.

Die Ersteinrichtung liest das Spiel mit PCSX2 aus; das geht nur am PC. Danach dessen Ordner `data` aufs Gerät bringen:
- in einen beliebigen Ordner kopieren und in der App auswählen (sie kopiert ihn zu sich, außer `launcher` und `setup`), oder
- per USB direkt nach `Android/data/io.github.endprodukt.thrilldrive3/files/data`.

Daneben liegen wie am PC `thrilldrive3.ini` und `textures/`, das Protokoll in `data/elf/run.log`. **Beim Deinstallieren löscht
Android alles davon, auch die Spielstände** (`data/save`).

## Bedienung

Pads und Lenkräder, die Android als Gamepad kennt, wie am PC. Der Touchscreen ist selbst ein (virtuelles) Pad mit der
Standardbelegung: linke Hälfte lenkt, von da aus, wo der Finger aufsetzt; rechts Gas, Bremse, Gänge, Start, Münze. MENU oder
die Zurück-Taste öffnen das Menü, dort ist der Finger die Maus. Wer die Belegung des Pads im Menü ändert, ändert auch die des
Touchscreens. Mit angeschlossenem Pad verschwinden die Tasten, bis der Bildschirm berührt wird.

Liegt die App im Hintergrund, hält das Spiel an.

## Worauf zu achten ist

- **Mischen im Shader.** Die GS rechnet `(A - B) * C + D` mit Faktoren bis 2. Am PC geht das mit einer zweiten Farbe als
  Mischfaktor (Dual-Source), fast immer richtig: Formeln mit Faktoren über 1 trifft es nicht. Handys lassen den Shader den
  Bildpunkt selbst lesen (`GL_EXT_shader_framebuffer_fetch`, Mali `GL_ARM_shader_framebuffer_fetch`); damit stimmen alle
  Formeln mit dem CPU-Renderer überein. Nur wo es das nicht gibt, gilt der Weg des PCs (`GL_EXT_blend_func_extended`), und
  ohne beides zeichnet die CPU. Was gewählt wurde, steht in `run.log` unter `[HD]`. Erzwingen für Tests:
  `PS2X_GLES_BLEND=ext|arm|dual`, ohne Tiefenbegrenzung: `PS2X_GLES_NO_CLAMP=1`.
- **Rechnen wie auf dem PC.** ARM läuft über sse2neon mit `SSE2NEON_PRECISE_MINMAX`, ohne `-ffast-math` und ohne
  zusammengezogenes Multiplizieren-Addieren (`cmake/ReleaseMode.cmake`), sonst weicht die Vektoreinheit ab.
- raylib schaltet `SDL_HINT_TOUCH_MOUSE_EVENTS` aus; `touch.cpp` schaltet es fürs Menü wieder ein.
- `SDL_Quit` der Pads (`td3_sdl_pads.cpp`) darf hier nichts tun, das Fenster gehört auch SDL (`linux/base.cpp`).

## Grenzen

- Kein Vulkan, also keine Effekte (Licht, Schatten, Regen, Spiegelungen).
- Keine öffentlichen Räume, Recomp Achievements oder UPnP: es gibt kein libcurl.
- BC7-Texturpacks zeichnen nur Geräte, die das Format können; WebP und PNG gehen überall.
