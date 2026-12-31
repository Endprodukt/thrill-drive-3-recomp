# Fortsetzen

Zuerst [STATUS.md](STATUS.md) lesen. Vergleich anderer Ports und Architekturwahl: [REFERENZPROJEKTE.md](REFERENZPROJEKTE.md).

## Nächster Schritt
Grafik, Launcher, Eingabe, Force Feedback und Englisch sind eingebaut. FFB-Test, Kalibrierung, Esc/P, Direktstart, Testmenü-Optionen (in beide Richtungen), Lampenausgänge, Linkspiel v4 mit Räumen (UPnP, Einladungscode, LAN-Suche, Ping im Warteraum), Hinweisen im Bild und Ping-Anzeige, Gamepad-Vorgaben aus dem MidV Recomp, RecompLauncher-Anbindung (`recomplauncher.json`, `--prepare`, `--play`, Recomp Achievements in `src/td3_achievements.cpp`; Prüfmodus: `RL_ACH_TEST=docs/achievements-list.json`, `RL_ACH_TEST_LOG=<Datei>`), Telemetrie-FFB und eine Leistungsrunde (STATUS.md, Wichtige Funde) sind erledigt. Leistung messen: Threads per `Get-Process`-Threadzeiten statt Stichproben (der Stichproben-Profiler überschätzte die IOP-Last stark), ohne `TD3_SHOTS`. Als Nächstes: Rückmeldungen (Lenkrad, besonders das Telemetrie-FFB; Link zwischen zwei PCs; Lampenprogramme), Vulkan messen und darauf aufbauen (Raytracing, STATUS.md, offene Punkte).

Effekte (Licht, Schein, Schatten, Spiegelungen, Regen) laufen nur mit Vulkan: `shaders/gs_effects.frag` (ein Durchgang je `PASS`), `FollowScene`/`CollectLight`/`ApplyEffects` in `gs_hd_vulkan.cpp`. Einzelheiten in STATUS. Nächster großer Schritt wäre Raytracing; die Entfernung je Bildpunkt liegt schon vor.

Seit dem 24.12.2026 dazu: Bodennebel (`fog`), Sonne (`sun`), Funken und Splitter (`sparks`, `PASS_SPARKS`, `impacts()` in `td3_host.cpp`), wechselnde Tropfen. Offen aus den Rückmeldungen des Nutzers: Unfallschütteln am echten Lenkrad bestätigen (die Unfallszene des Spiels mit Kamerawechsel ist nie aufgezeichnet worden; dafür vorübergehend die Telemetrie je Bild ins Log schreiben und selbst hineinfahren), Lichtfehler auf der Straße in Europa morgens (vermutlich behoben, nicht nachgestellt), vereinzelt beleuchtete Fenster in der Dämmerung (nicht gebaut). Die Linsenblende des Spiels fragt den Tiefenpuffer ab; mit OpenGL und Vulkan antwortet `GSHdRecorder::CoverSight` (STATUS). Das Wetter einer Strecke wechselt zwischen Testläufen; einen Lauf wiederholen, bis die Himmelsfarbe passt. Telemetrie: Kontaktbit 1 linke Wand, 2 rechte, 4 Fahrzeug, 8 harter Schlag. Der Game-Thread rundet seit dem 24.12.2026 wie die EE zur Null (`PS2X_EE_ROUND=nearest` für das alte Verhalten); gemeldetes Hängenbleiben der Gegner ist nicht nachgestellt (STATUS).

Linktest auf einem PC: `linkn.py <config.json>` im Scratchpad startet bis zu acht Spiele (je eigene INI und `TD3_SAVE_DIR`, `network.xml` mit ID 1-4 in saveA..D), schickt Tasten (`A30:k0D`), beendet oder startet Spiele neu (kill, restart) und legt ein Bildblatt `sheet.png` an. Achtung: der Index eines Bildes ist eine Sekunde kleiner als die Zeit. Schlechte Leitung im Spiel nachstellen: `TD3_LINK_LAG`, `TD3_LINK_JITTER` (ms), `TD3_LINK_LOSS`, `TD3_LINK_DUP` (%). Der Scratchpad kann verschwinden; die Skripte sind schnell neu geschrieben.

Straßen und Passanten (26.12.2026, STATUS): im HD-Pack (WebP und BC7) und auf D: installiert. Einzelne Bilder austauschen: nach `work/texpack/neu`, dann `work/texpack/merge.py <altes Pack> <Ordner oder BC7-Teilpack> <neues Pack>`.

Ruckler suchen: Bleibt das Bild stehen, zuerst die PS2-Takte prüfen (`TD3_THREADS=1`: „laufend 0“ bei bereitem Hauptthread heißt, die Laufzeit wartet auf die Uhr). Das Spiel läuft seit dem 26.12.2026 mit achtfachem Rechentakt (`setGuestSpeed(8)`, STATUS).

Linux (26.12.2026, [LINUX.md](LINUX.md)): Programm, Launcher, Ersteinrichtung und Paket sind fertig, geprüft nur in WSL. Offen: Probe auf dem Steam Deck. Veröffentlicht ist v0.1.2; neue Releases nur auf Zuruf des Nutzers. Eintrag bei RecompLauncher: siehe STATUS.

Android (30.12.2026, [ANDROID.md](ANDROID.md)): die App ist angelegt und mit Platzhaltern statt des Spielcodes gebaut und im Emulator gestartet. Als Nächstes: am PC mit dem echten Code bauen (`tools/build_android.ps1`) und auf einem Handy ausprobieren (Tempo, Bild, Touch).

Verkehr (26.12.2026, `src/td3_traffic.cpp`, STATUS): erscheint bis 700 m voraus (`kAppear`); offen ist das Urteil des Nutzers auf Autobahnen.

Menü im Spiel (25.12.2026, STATUS): offen ist die Probe mit echtem Pad (Home, Bildschirmtastatur), einfachem Joystick und die Menütöne nach Gehör.

Testmenü per `drive2.py` bedienen: Tasten mit mindestens 1 s Abstand, der erste Druck nach dem Öffnen eines Menüs geht manchmal verloren; Ergebnis lieber an `work/save/nvram/config.xml` prüfen.
Streckenwahl per Taste: Lenkung halten, bis die Strecke bestätigt ist (Tippen springt zurück auf Japan); Fahrzeug und Situation reagieren auf Tippen.
Situation gezielt wählen: der Einschlag springt je nach Dauer null bis drei Schritte, also nicht blind. `linkn.py` kennt dafür das Ereignis `F38.2:f1cc` (bis Sekunde 0x1cc/10 am Sekundenbild erkennen, ob „Foggy“ steht, sonst 0,4 s nach rechts lenken); die Bestätigungen danach später legen (46,6 und 47,5 s). Aufblitzen sucht man mit einem Mitschnitt jedes Bildes (vorübergehender Block in `td3_host.cpp` hinter `TD3_SHOTS`, 645x270 roh in eine Datei) und dem Vergleich jedes Bildes mit seinen Nachbarn; die gelben Leitpfeile des Spiels dabei ausnehmen.
Vom Nutzer am Lenkrad zu bestätigen (Stand 25.12.2026 abends): Unfallschlag links-rechts-links, Gesamtstärke bei 40 %, Motorbrummen; im Bild: Aufblitzen in Europa (Foggy, Morning), Autos ohne Licht bei Nacht und Regen, Stärke von Bloom und Laternen.

## Arbeitsablauf
1. `src/` oder `tools/ext/PS2Recomp` ändern, dann `bash tools/dev.sh 25` (`exit 124` heißt nur: Zeit abgelaufen). Protokoll: `work/elf/run.log`.
2. Testrennen, Tastencodes hexadezimal. Das Rennen startet bei etwa 106 s und endet bei etwa 300 s:
   `PS2X_PERF_LOG=1 python tools/drive.py 215 47:k35 48:k35 49:k35 50:k35 53:k0D 59:k0D 67:k0D 71:k0D 75:k26,400 79:k26,400 89:d26 165:s 212:s`
   Testläufe brauchen `TD3_TEST_KEYS=1` und am besten eine eigene `TD3_INI` (Fenster, `[ffb] enabled = 0`), damit sich kein Lenkrad bewegt.
   Öffentliche Räume prüfen (STATUS.md): ein kleiner Ersatz für ntfy.sh (POST /<topic> legt eine Zeile ab, GET /<topic>/json liefert sie als JSON-Zeilen ohne Ende, zuerst `{"event":"open"}`), zwei Launcher in eigenen Ordnern mit `TD3_ROOMS`, `TD3_STUN`, `TD3_LAUNCHER_ROOM=public:2` und `first`; was geschieht, steht in `network.log` neben dem jeweiligen Programm. Die Netzdateien `td3_reach`, `td3_tunnel`, `td3_seal` stammen aus `F:\cruisin-usa-pc\pc\src\net` (nur Namen geändert): Korrekturen dort hier nachziehen.
   Leistung messen: `PS2X_PERF_LOG=1` (Bildrate, längster Bildabstand, verspätete Bilder), `PS2X_VK_TIMES=1` (GPU-Zeit je Abschnitt), `python tools/prof_threads.py <von> <bis> <Ausgabe>` (Last je Thread und heißeste Funktionen), `python tools/prof_stacks.py <von> <bis> <Ausgabe> <min %> <max %>` (worauf ein Thread wartet). Mit `vsync = 0` messen und allein: ist der Bildschirm aus oder gesperrt, setzt Windows nur etwa 13-mal je Sekunde zusammen, und Vulkan zeigt mit V-Sync dann rund 30 Bilder (OpenGL nicht). Prüfen: `DwmFlush` dauert dann rund 78 statt 16,7 ms.
   Absturz deuten: `python tools/crash_names.py <run.log> <Liste>`. Die Liste entsteht beim Bauen (`ps2EntryRunner.map` neben der EXE) und beim Paketbau (`release/Thrill-Drive-3-Recomp-*.map`, nie veröffentlichen, zu jeder Version aufheben); für die Fassung auf D: `release/installed-D.map`. Der Bau in der Meldung muss zum Zeitstempel der Liste passen.
3. Launcher bauen: `tools/build_launcher.ps1`. Bild einer Seite: `TD3_LAUNCHER_PAGE=<n>`, `TD3_LAUNCHER_TAB=<n>`, `TD3_LAUNCHER_SHOT=<png>`.
   Gestaltung: alle Seiten englisch, Farben und Bausteine wie im MidV Recomp (`applyMenuStyle`, `combo`, `edited`, `help`); neue Seiten kommen in `td3_menu.cpp`, damit Launcher und Spiel sie teilen.
   `td3_*.cpp` werden einzeln übersetzt: `windows.h` und `raylib.h` nie in dieselbe Datei.
4. Release: `tools/make_release.ps1` (alten Ordner unter `release/` vorher entfernen; braucht `emu/dl/PCSX2-windows-Qt-x64-AVX2-sha.b6fb42b.zip`, daraus baut `tools/make_setup_pak.py` `data/launcher/setup.pak`). Danach in einem leeren Ordner mit den Rohdateien des Nutzers den Erststart prüfen.
   Bilder vom Vollbild mit `PrintWindow` oder GDI (`tools/drive.py`) bleiben stehen; im Fenster testen oder über Desktop Duplication aufnehmen.
5. Nach Änderungen an PS2Recomp `sh tools/save_patch.sh` ausführen.
   IOP-Module: `tools/iop_recomp.py` läuft in `recompile.ps1` mit. Nach Änderungen daran oder am IOP-Interpreter ein Rennen mit `PS2X_IOP_VERIFY=1` fahren und im Protokoll nach `differ` sehen (muss `0 differ` melden). Ton aufnehmen: `PS2X_AUDIO_CAPTURE=<wav>`.
6. Tests von PS2Recomp: mit `-DPS2X_BUILD_TEST=ON` in einen eigenen Ordner (`out/tests`) bauen, Ziel `ps2x_tests`, aus `ps2xTest` starten. Stand: 524 von 524 bestehen.
7. HD-Texturen (alles Spieldaten, nie ins Repo; Arbeitsordner `work/texpack`): Export über den Knopf "Export textures" nach `textures/dump` (mit `files.txt`), hochrechnen nach `work/texpack/upscaled`, HUD und Menüs neu zeichnen mit `tools/texredraw.py` (STATUS.md, Wichtige Funde; Plan in `work/texpack/redraw`), Ergebnis über die hochgerechneten Bilder legen und mit `python tools/texpack.py <Ordner> <Pack.zip> --quality 90` packen, Pack nach `textures/replace`. Schriften, die `apply` nicht setzen konnte, erzwingt `work/texpack/redraw/force.py work/texpack/src` (nach `build_plan.py`, vor `apply`; Ziel zuletzt `redraw/out2`); danach kommen die geänderten Texturen, die Hinweise (`redraw/hints.py`), die Überschriften der Auswahl (`redraw/shimmer.py`), die Warte-Tafel (`redraw/standby.py`, unter zwei Namen: 018C37D6F314C7E8 und BA48AF9E2547DBD6) und die Scheibe (`redraw/glass`) verlustfrei ins WebP-Pack und daraus das BC7-Pack. Python mit numpy, Pillow, OpenCV: `D:/Chainner/python/python/python.exe`. Eine lose `tex_*.png` in `textures/replace` hat Vorrang vor dem ZIP. Der KI-Lauf für die Welttexturen (`work/texpack/gen`) ist seit dem 25.12.2026 fertig (1459 Bilder in `gen/raw`, nachbearbeitet mit `gen/world_post.py` nach `gen/fin`). Das Pack baut `gen/build.py <altes.zip> <neues.zip>` (in `work/texpack`): es nimmt das bisherige Pack mit dem neu gezeichneten HUD und ersetzt darin die Welttexturen; `ZURUECK` im Skript nennt die Nummern, bei denen das hochgerechnete Bild bleibt. Durchsicht: `gen/coh.py` (Schlieren, Farbflecken), `gen/rg.py` (Blätter aller Straßen und Böden), `gen/look.py`. Das Pack davor liegt als `work/texpack/Thrill Drive 3 HD alt.zip`. Im Spieleordner liegt seit dem 25.12.2026 die BC7-Fassung: `python tools/texbc7.py "work/texpack/Thrill Drive 3 HD.zip" "work/texpack/Thrill Drive 3 HD BC7.zip"` (gut zwei Minuten; braucht `work/bc7pack.dll`, Bauzeile und Herkunft des Kodierers stehen in `tools/bc7pack.cpp`, dessen Quelltext liegt in `tools/ext/bc7enc`). Das WebP-Pack bleibt die Vorlage. ComfyUI läuft nicht mehr.

## Schalter (Umgebungsvariablen)
| Name | Wirkung |
|---|---|
| `PS2X_PERF_LOG=1` | Bildrate und Tonaussetzer alle 5 s (`guest_vps` soll 60 sein) |
| `PS2X_GS_STATS=1` | Auslastung des Grafik-Threads |
| `PS2X_GS_GAPS=1` | je einmal ins Log (`[gs:gap]`), was das Spiel verlangt und die HD-Renderer auslassen: Textur aus dem Speicher eines gezeichneten Bilds oder aus dem Tiefenpuffer, Kopie oder Rücklesen eines Bilds, Alphatest des Ziels, PABE, Teilmasken; Zeilen mit `done:` können sie inzwischen |
| `PS2X_AUDIO_CAPTURE=<datei.wav>` | Ton aufzeichnen |
| `PS2X_VU_CHECK=1` | schneller VU1-Kern gegen das genaue Modell |
| `PS2X_VU_FAST=0`, `PS2X_VIF1_ASYNC=0`, `PS2X_GS_ASYNC=0`, `PS2X_IOP_FASTBATCH=0` | Beschleunigungen abschalten (Fehlersuche) |
| `PS2X_EE_ROUND=nearest` | Gleitkomma der EE zum Nächsten runden statt zur Null (altes Verhalten, zum Vergleich) |
| `TD3_FORCE=1` | jeden Kraftbefehl des Spiels ausgeben |
| `TD3_SHOTS=<ordner>` | jede Sekunde ein Bild des fertigen Fensters (`shot_<s>.png`); Bilder von außen bleiben bei ausgeschaltetem Bildschirm stehen. Kostet Bildrate (etwa 54 statt 60): für Leistungsmessungen weglassen |
| `TD3_LINK`, `TD3_LINK_ADDRESS`, `TD3_LINK_PORT`, `TD3_LINK_ID` | Verbund für diesen Start (setzt der Launcher aus einem Raum): host oder join, Adresse des Gastgebers, Port, NETWORK ID |
| `TD3_TEST_KEYS=1`, `TD3_INI=<datei>` | Tasten als Fensternachrichten annehmen, andere Einstellungsdatei |
| `TD3_THREADS=1`, `TD3_FILES=1`, `TD3_PEEK=addr,addr` | Threads, Dateizugriffe, Speicherstellen ausgeben |

## Emulator
- `emu/start.ps1` bootet mit `-bios`. Eine `.py2`-Datei per Kommandozeile endet mit "Failed to initialize CDVD", deshalb stehen die Einstellungen global in `pcsx2/inis/PCSX2.ini`.
- Das Log in `pcsx2/logs/` ist erst nach dem Beenden lesbar.
- Ladezustand erneut sichern: kurz nach dem Start pollen, bis der Code bei 0x100208 bzw. der `MWo3`-Header bei 0x300000 auftaucht (Hauptprogramm nach ca. 12 s, Overlay nach ca. 50 s).

## Quellen
- Recompiler: https://github.com/ran-j/PS2Recomp (GPL-3.0)
- Vorbild für PS2-Arcade und erste Runtime-Wahl: https://github.com/davidptrssvea/Vampire-Night-Recomp
- Vorbild für Bedienung und Lenkrad: https://github.com/spita90/konami-viper-recomp
- Alternative Runtime-Basis mit PCSX2-GS, microVU, SPU2: https://github.com/w1284603830/PS2Recomp-Fixer
- I/O-Referenz im Fork: `pcsx2/USB/usb-python2/` (`usb-python2.cpp`, `devices/acio.cpp`, `thrilldrive_handle.cpp`, `thrilldrive_belt.cpp`)
- Hardwaredoku: MAME `src/mame/konami/kpython2.cpp`
- Fork-Issues zu diesem Spiel: #2 (Boot-Hang), #3 (Analogeingaben)

## Regeln
Git (lokal, ohne Remote): `.gitignore` lässt nur `src`, `launcher`, `android`, `tools` (ohne `tools/ext`), `patches`, `docs`, `release_files`, `third_party` und `start.ps1` zu. PS2Recomp ist ein eigenes Repository unter `tools/ext/PS2Recomp`; seine Änderungen vor jedem Commit mit `sh tools/save_patch.sh` in den Patch übernehmen.
ROMs, BIOS, Schlüssel, RAM-Dumps und generierter C++-Code gehören nicht in ein öffentliches Repo.
