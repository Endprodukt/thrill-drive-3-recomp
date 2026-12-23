# Fortsetzen

Zuerst [STATUS.md](STATUS.md) lesen. Vergleich anderer Ports und Architekturwahl: [REFERENZPROJEKTE.md](REFERENZPROJEKTE.md).

## Nächster Schritt
Grafik, Launcher, Eingabe, Force Feedback und Englisch sind eingebaut. FFB-Test, Kalibrierung, Esc/P, Direktstart, Testmenü-Optionen (in beide Richtungen), Lampenausgänge, Linkspiel v4 mit Räumen (UPnP, Einladungscode, LAN-Suche, Ping im Warteraum), Hinweisen im Bild und Ping-Anzeige, Gamepad-Vorgaben aus dem MidV Recomp, RecompLauncher-Anbindung (`recomplauncher.json`, `--prepare`, `--play`, Recomp Achievements in `src/td3_achievements.cpp`; Prüfmodus: `RL_ACH_TEST=docs/achievements-list.json`, `RL_ACH_TEST_LOG=<Datei>`), Telemetrie-FFB und eine Leistungsrunde (STATUS.md, Wichtige Funde) sind erledigt. Leistung messen: Threads per `Get-Process`-Threadzeiten statt Stichproben (der Stichproben-Profiler überschätzte die IOP-Last stark), ohne `TD3_SHOTS`. Als Nächstes: Rückmeldungen (Lenkrad, besonders das Telemetrie-FFB; Link zwischen zwei PCs; Lampenprogramme), Vulkan (STATUS.md, offene Punkte).

Linktest auf einem PC: `linkn.py <config.json>` im Scratchpad startet bis zu acht Spiele (je eigene INI und `TD3_SAVE_DIR`, `network.xml` mit ID 1-4 in saveA..D), schickt Tasten (`A30:k0D`), beendet oder startet Spiele neu (kill, restart) und legt ein Bildblatt `sheet.png` an. Achtung: der Index eines Bildes ist eine Sekunde kleiner als die Zeit. Schlechte Leitung im Spiel nachstellen: `TD3_LINK_LAG`, `TD3_LINK_JITTER` (ms), `TD3_LINK_LOSS`, `TD3_LINK_DUP` (%). Der Scratchpad kann verschwinden; die Skripte sind schnell neu geschrieben.

Testmenü per `drive2.py` bedienen: Tasten mit mindestens 1 s Abstand, der erste Druck nach dem Öffnen eines Menüs geht manchmal verloren; Ergebnis lieber an `work/save/nvram/config.xml` prüfen.
Streckenwahl per Taste: Lenkung halten, bis die Strecke bestätigt ist (Tippen springt zurück auf Japan); Fahrzeug und Situation reagieren auf Tippen.

## Arbeitsablauf
1. `src/` oder `tools/ext/PS2Recomp` ändern, dann `bash tools/dev.sh 25` (`exit 124` heißt nur: Zeit abgelaufen). Protokoll: `work/elf/run.log`.
2. Testrennen, Tastencodes hexadezimal. Das Rennen startet bei etwa 106 s und endet bei etwa 300 s:
   `PS2X_PERF_LOG=1 python tools/drive.py 215 47:k35 48:k35 49:k35 50:k35 53:k0D 59:k0D 67:k0D 71:k0D 75:k26,400 79:k26,400 89:d26 165:s 212:s`
   Testläufe brauchen `TD3_TEST_KEYS=1` und am besten eine eigene `TD3_INI` (Fenster, `[ffb] enabled = 0`), damit sich kein Lenkrad bewegt.
3. Launcher bauen: `tools/build_launcher.ps1`. Bild einer Seite: `TD3_LAUNCHER_PAGE=<n>`, `TD3_LAUNCHER_TAB=<n>`, `TD3_LAUNCHER_SHOT=<png>`.
   Gestaltung: alle Seiten englisch, Farben und Bausteine wie im MidV Recomp (`applyMenuStyle`, `combo`, `edited`, `help`); neue Seiten kommen in `td3_menu.cpp`, damit Launcher und Spiel sie teilen.
   `td3_*.cpp` werden einzeln übersetzt: `windows.h` und `raylib.h` nie in dieselbe Datei.
4. Release: `tools/make_release.ps1` (alten Ordner unter `release/` vorher entfernen; braucht `emu/dl/PCSX2-windows-Qt-x64-AVX2-sha.b6fb42b.zip`, daraus baut `tools/make_setup_pak.py` `data/launcher/setup.pak`). Danach in einem leeren Ordner mit den Rohdateien des Nutzers den Erststart prüfen.
   Bilder vom Vollbild mit `PrintWindow` oder GDI (`tools/drive.py`) bleiben stehen; im Fenster testen oder über Desktop Duplication aufnehmen.
5. Nach Änderungen an PS2Recomp `sh tools/save_patch.sh` ausführen.
   IOP-Module: `tools/iop_recomp.py` läuft in `recompile.ps1` mit. Nach Änderungen daran oder am IOP-Interpreter ein Rennen mit `PS2X_IOP_VERIFY=1` fahren und im Protokoll nach `differ` sehen (muss `0 differ` melden). Ton aufnehmen: `PS2X_AUDIO_CAPTURE=<wav>`.
6. Tests von PS2Recomp: mit `-DPS2X_BUILD_TEST=ON` in einen eigenen Ordner (`out/tests`) bauen, Ziel `ps2x_tests`, aus `ps2xTest` starten. Stand: 524 von 524 bestehen.

## Schalter (Umgebungsvariablen)
| Name | Wirkung |
|---|---|
| `PS2X_PERF_LOG=1` | Bildrate und Tonaussetzer alle 5 s (`guest_vps` soll 60 sein) |
| `PS2X_GS_STATS=1` | Auslastung des Grafik-Threads |
| `PS2X_AUDIO_CAPTURE=<datei.wav>` | Ton aufzeichnen |
| `PS2X_VU_CHECK=1` | schneller VU1-Kern gegen das genaue Modell |
| `PS2X_VU_FAST=0`, `PS2X_VIF1_ASYNC=0`, `PS2X_GS_ASYNC=0`, `PS2X_IOP_FASTBATCH=0` | Beschleunigungen abschalten (Fehlersuche) |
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
Git (lokal, ohne Remote): `.gitignore` lässt nur `src`, `launcher`, `tools` (ohne `tools/ext`), `patches`, `docs`, `release_files`, `third_party` und `start.ps1` zu. PS2Recomp ist ein eigenes Repository unter `tools/ext/PS2Recomp`; seine Änderungen vor jedem Commit mit `sh tools/save_patch.sh` in den Patch übernehmen.
ROMs, BIOS, Schlüssel, RAM-Dumps und generierter C++-Code gehören nicht in ein öffentliches Repo.
