# Thrill Drive 3 Recomp: Status

Stand: 2026-12-20. Phase: Die native Version ist spielbar, mit Launcher, Lenkrad und Englisch.

## Ergebnis
- **Nativ:** `start.ps1` startet das Spiel. Geprüft: Menü, Streckenwahl, ganzes Rennen mit Verkehr, Unfällen, Tanken und Schäden, Spielende, Namenseingabe, Musik und Effekte. Das Spiel rechnet 30 Bilder pro Sekunde, jedes über zwei Bildwechsel.
- **Tempo:** Testlauf über 340 s mit ganzem Rennen: durchgehend 60 Bildwechsel pro Sekunde (alle 67 Messwerte mindestens 59), kein Tonaussetzer.
- **Emulator:** `emu/start.ps1` startet das Spiel im Referenz-Emulator.

## Bedienung
- `Thrill Drive 3 Launcher.exe` (oder `start.ps1`) öffnet den Launcher, `start.ps1 -Direct` startet das Spiel direkt. Esc öffnet dieselben Seiten im Spiel und hält es an. Alles steht in `thrilldrive3.ini`.
- Bild: randloses Vollbild, interne Auflösung bis 8x, 4:3 / 16:9 / 21:9, Anzeigen am Rand. Videos und Hinweise bleiben 4:3.
- Tasten (Vorgabe): Münze 5, Start Enter, Gas/Bremse Pfeil hoch/runter, Lenken Pfeil links/rechts, Gang E/Q, Gurt B, Test F2, Service F3, Menü Esc. 2 Münzen pro Spiel.
- Gamepad (Vorgabe): Stick, RT Gas, LT Bremse, RB/LB Gang, Back Münze, Start, Y Gurt, Home Menü.
- Lenkräder: Achsen und Knöpfe im Launcher unter Controls belegen, dort auch die Kurven. Dem Spiel wird bei jedem Start die volle Kalibrierung 0..0xFFFF, Mitte 0x8000, vorgegeben.
- Sprache: Launcher, Home. Englisch (Vorgabe) oder Japanisch, beides von Konami.
- Spielstände liegen in `work/save`. Fehlende oder leere Speicherdateien werden in Werkseinstellung angelegt (`src/td3_factory.h`), damit beim ersten Start niemand im Testmenü etwas bestätigen oder kalibrieren muss.

## Release-Paket
- `tools/make_release.ps1` baut `release/Thrill Drive 3 Recomp/`. Mit `-Public` (zum Weitergeben) kommen `source.zip` in den Ordner und ein ZIP daneben. Vorher `recompile.ps1` und `build_launcher.ps1`. Texte: `release_files/`.
- Im Paket heißt `work` `data`; der Launcher erkennt es an `Thrill Drive 3.exe`. Der Nutzer legt CHD, `thrild3j.zip`, `kpython2.zip` und `kek.bin`/`eks.bin`/`cks.bin` in `roms`; fehlt etwas, nennt der Launcher es.
- Erster Druck auf PLAY (rund 60 s, Ladebildschirm, danach startet das Spiel): `launcher/disc.cpp` entpackt die Spieldaten. `launcher/readout.cpp` schreibt die Platte als Datei mit Lücken nach `data/setup`, startet den mitgelieferten PCSX2-Fork unsichtbar auf einem eigenen Desktop, liest Programm und drei IRX aus dessen Speicher (jeder Teil wird per Prüfsumme bestätigt), baut `td3.elf` wie `tools/make_elf.py` und räumt auf. Klappt es im schnellen Lauf nicht, folgt einer im normalen Tempo. Nach einem Fehler bleibt `data/elf/setup.log`. Fertige `td3.elf`/IRX in `roms` gehen weiterhin.
- Prüfhilfen: `TD3_LAUNCHER_PLAY=1` (wie PLAY), `TD3_LAUNCHER_INSTALL=1` (ohne Fenster, Ergebnis in `install.log`).
- Logo `launcher/logo.png`, Symbol `src/td3_icon.ico`, Ladebild `src/td3_loading.png` (Konamis Flyer) stecken in den EXE-Dateien. Es sind Konamis Bilder.
- Ladebildschirm im Spiel (`HostUi::drawLoading`): verdeckt Systemstart und Prüfbildschirme, bis der Vorspann beim Konami-Logo ist (Abschnitt und Schritt bei 0x1EE9538). Bis dahin läuft das Spiel ungebremst und stumm (`PS2HostVideo::unthrottled`), rund 4-5 s statt 28 s. Testtaste oder 60 s geben das Bild immer frei.
- Nicht enthalten: Spieldaten, `td3.elf`, die drei IRX-Module, BIOS, Dongle, Schlüssel, `launcher/assets`. Die Schlüsseldateien sind in keinem MAME-Set, der Nutzer muss sie selbst haben.

## Aufbau der nativen Version
- `src/td3_overrides.cpp` ersetzt Hardwareabfragen und spiegelt das Netzwerk auf sich selbst. `src/td3_io.cpp` bildet das P2IO-Board nach (Tasten, Münze, Gurt, Lenkrad).
- `src/td3_host.cpp` verbindet Fenster, Menü, Geräte und Spiel. `src/td3_menu.*` und `src/td3_controls_page.*` zeichnen die Seiten für Launcher und Spiel, `src/td3_settings.*` lädt und speichert.
- `src/td3_devices.*` (DirectInput, XInput, Lenkradmotor), `src/td3_sdl_pads.*` (SDL3), `src/td3_controls.*` (Belegung, Kurven, Kraft) stammen aus dem MidV Recomp. `SDL3.dll` liegt neben beiden EXE-Dateien.
- `GSHdRecorder` / `GSHdRenderer` in PS2Recomp zeichnen das Bild in hoher Auflösung und rücken Anzeigen an den Rand (`kHudAreas` in `td3_host.cpp`).
- Die originalen IOP-Module (Ton, Dateien) laufen im R3000A-Interpreter von PS2Recomp.
- `tools/vu1_recomp` übersetzt die 11 Mikroprogramme der VU1 vorab nach C++. Die Runtime erkennt sie an der Prüfsumme; Unbekanntes läuft im Interpreter. Im Messprogramm mehr als zehnmal so schnell, Ergebnis bitgleich (40 Mio. Läufe verglichen).
- VIF1/VU1 und die Grafik (GS) haben je einen eigenen Thread.
- Alle Änderungen an PS2Recomp stehen in `patches/ps2recomp.patch`.

## Wichtige Funde
- **Undurchsichtige Scheibe:** PS2Recomp brach DMA-Ketten nach 4096 Tags ohne Meldung ab. Das Spiel nutzt bis zu 8037. Danach fehlten Bilddaten, der GIF-Strom verrutschte, und Texturdaten landeten im Register PABE, das Transparenz abschaltet. Grenze jetzt 262.144, mit Meldung `cut off after`. Auch `[VU1 reserved lower] pc=0x550` kam daher.
- **Ton:** Der KORG-Treiber braucht IOP-Alarme (2-ms-Takt) und Aufrufe vom IOP zum EE. Beides fehlte in PS2Recomp.
- **Fehlende Menütöne:** Aufrufe in die IOP-Module endeten ohne Meldung nach 2 Mio. Befehlen. Große Klangbänke (Menü, Motor, Zusammenstöße) brauchen mehr, blieben halb geladen, und der KORG-Treiber übergeht sie dann still. Grenze jetzt 200 Mio., mit Meldung `guest call cut off`.
- **Knistern:** Der KORG-Treiber blendet jede Lautstärkeänderung über die Sweep-Funktion des SPU2 (Register mit Bit 15). Die Nachbildung sprang stattdessen auf volle Lautstärke, 30-mal je Sekunde. Sweeps laufen jetzt richtig (`tickVolume`). Dazu liefen IOP-Aufrufe der EE-Uhr voraus, der Ton war dadurch zu schnell und wurde laufend nachgeregelt (`eeTargetCycle`).
- **Engpass GS-Thread:** Dichte Szenen schicken über 900.000 Dreiecke pro Sekunde. Gleiche Zeichenzustände hintereinander werden nur einmal geprüft.

- **Force Feedback:** Das Spiel übergibt seine Kraft an 0x38BA40 (Drehmoment, Vibrationsstärke, -periode, Dämpfung), etwa zehnmal pro Sekunde. Positiv drückt nach rechts. Zentrierung: 16 + 32·|Lenkung|, Dämpfung 32 + 64·|Lenkung|. Der DIP-Schalter, der die motorgetriebene Kalibrierung abschaltet, sperrt auch das Absenden, deshalb greift `wheelForceSet` die Werte vorher ab. Testmenü, I/O CHECK, OUTPUT CHECK, STEERING WHEEL: erst links, dann rechts, je in Stufen von 16 bis 127 (eine pro Sekunde, höchstens 10 s je Richtung), Dämpfung 254; bewegt sich das Lenkrad nicht, meldet das Spiel ERROR.
- **Testmenü-Optionen:** `work/save/nvram/config.xml` (binär, ohne Prüfsumme): nach `<name>\0` folgt der Wert. `gameopt`: `language` (0 Japanisch, 1 Englisch), `currency` (Yen, US-Dollar, Euro, Pfund, HK-Dollar), `speed_meter` (km/h, MPH), `difficulty0..2`, `crash_level`, `usa_shimmer`, `seat_belt_power`. `coin`: `free`, `start`, `continue`, `join`, `slot0`, `stack`. `sound`: `bgm_vol`, `voice_vol`, `se_vol`, `attract`, `bgm_in_gm`, `scream_in_am`, `police_siren`.

## Tasten im Emulator (`[Python2]` in `PCSX2.ini`)
Münze 5, Start Enter, Gas/Bremse Pfeil hoch/runter, Lenken Pfeil links/rechts, Gang W/S, Gurt B, Test F5, Service F6. Im Servicemenü bewegt W die Auswahl nach unten, S nach oben. 2 Münzen pro Spiel.

## Speicheraufbau (aus eigenen RAM-Abzügen)
| Bereich | Inhalt |
|---|---|
| 0x100000-0x197000 | Hauptprogramm, Code (Einsprung 0x100100, `main` 0x100858) |
| 0x197000-0x1B1580 / -0x2E13F0 | Hauptprogramm, Daten / BSS |
| 0x300000-0x421100 | Overlay `app.bin`, Spielcode |
| 0x421100-0x435EC0 | VU-Mikrocode (im Original Teil von .text) |
| 0x435EC0-0x49FF40 | Overlay-Daten, danach BSS bis 0x1FB4C40 |
| 0x1800000-ca. 0x1844000 | Startmodul: Wird von `main` aufgerufen und danach entladen, später vom BSS des Overlays überschrieben. Vermutlich Netzwerk-/Update-Bildschirm |

- Der Overlay-Code blieb in allen drei Abzügen (Boot, Demo, Rennen) unverändert. 885 Codewörter ab 0x300098 sind Importsprünge ins Hauptprogramm, die beim Laden eingetragen werden.
- Das Hauptprogramm entschlüsselt beim Start Blöcke zwischen 0x138D0C und 0x13A82C.
- Nicht übersetzbar sind nur 76 Funktionen im Hauptprogramm, fast alle in 0x12AD50-0x145000 (hohe Entropie, vermutlich geschützter DNAS-Teil). Der Spielcode im Overlay hat keine nicht übersetzbaren Anweisungen.

## Fakten aus dem Dump (`Roms/`)
- Set `thrild3j`, D44:J:A, Version 20050316-102. Der SHA1 im CHD-Header und die CRCs in der ZIP entsprechen dem MAME-Treiber `konami/kpython2.cpp`.
- MAME markiert CHD und schwarzen Dongle als BAD_DUMP, das Spiel als NOT_WORKING / NO_SOUND.
- `ps2_nvram` enthält die ILINK-ID bei 0x1E0-0x1E7. Das BIOS `ps2-0190j-20030822.bin` fehlt in `Roms/`, liegt aber in `D:\Mame\roms\kpython2.zip`.
- HDD: APA/PFS, 40 GB logisch. Spielpartition `PC.KNAC_00001.00672.D44-JA` ab Sektor 6291456 (1 GiB, 31 Dateien, 555 MiB).

| Dateien | Zustand |
|---|---|
| `app.bin` (Spielprogramm, 1.708.432 Bytes) | verschlüsselt (Entropie 8,0) |
| `irx/*` (IOP-Module, u. a. `p2io`, `python2`, `cri_adxi`, `korgivag`) | verschlüsselt |
| `game.rc`, `ENTRY.TBL` | verschlüsselt |
| 15 AFS-Archive (553 MiB): BD1 (Modelle/Maps), ADX (Musik/Stimmen), VSF/PRJ (Effekte) | im Klartext |

`app.bin.info` ist ein unverschlüsselter Metrowerks-Overlay-Header (`MWo3`):

| Feld | Wert |
|---|---|
| Ladeadresse | 0x00300000 |
| Code | 0x135EC0 (ca. 317.000 Instruktionen) |
| Daten | 0x06A080 |
| BSS | 0x1B14D00 |
| Statische Konstruktoren | 0x49EBB0-0x49EBC8 |

Die Feldfolge ist am entschlüsselten Speicherabbild bestätigt.

## Werkzeuge
- `tools/build_ps2recomp.ps1`: holt PS2Recomp `ccc1655`, wendet `patches/ps2recomp.patch` an und baut es mit ClangCL.
- `tools/save_patch.sh`: sichert Änderungen an PS2Recomp in den Patch, ohne den Code aus dem Spiel.
- `tools/dev.sh <s>`: baut `src/` und startet das Spiel für s Sekunden.
- `tools/drive.py`: spielt Tasten ab und macht Bilder (siehe RESUME.md).
- `tools/dump_ram.py <pid> <ziel>`: sichert EE- und IOP-RAM aus dem laufenden Emulator. Abzüge: `work/dump1` (Boot), `work/dump_attract`, `work/dump_race`, `work/fresh` (direkt nach dem Laden, vor dem Start).
- `tools/make_elf.py`: baut ELF und Funktionsliste aus den Abzügen.
- `tools/recompile.ps1`: ganze Kette bis zur EXE (ca. 10 Minuten), mit `-SkipTranslate` nur der Build.
- `tools/td3_assets.py`: entpackt die Spielpartition nach `work/game` und wandelt Texturen nach `work/png` (9.192 von 9.194; zwei TEX-Blöcke haben zu wenig Bilddaten).
- BD1-Container: Anzahl bei 0x10, dann Paare (Offset, Größe | Flags << 24), verschachtelbar. Blocktypen: TIM2, TEX (Texturen); PED, BON, EA, SHD, EPD, LPD, OCP, SPD, HCD, MTB, SHP (noch nicht untersucht).

## Offene Punkte
- [ ] Seite „Game" im Launcher mit den Optionen des Testmenüs: Free Play, Münzen, Schwierigkeit je Strecke, Unfallstufe, km/h oder MPH, Währung, Lautstärken (Felder siehe „Testmenü-Optionen"; Wertebereiche im Testmenü prüfen; Eintrag wie `applyLanguage` in `td3_overrides.cpp`)
- [ ] Erststart auf einem zweiten PC prüfen (andere Grafikkarte, Virenschutz, ohne Netzwerk)
- [ ] Force Feedback am echten Lenkrad beurteilen (Richtung, Stärke, Vibrationsperiode), danach verfeinern
- [ ] Gamepads über XInput und SDL3 mit echtem Gerät testen
- [ ] CPU-Renderer, Alt+Enter, Monitorwahl, 16:9 und Änderungen im laufenden Esc-Menü durchtesten
- [ ] Seitenspiegel des Transporters zeigt nur eine einfarbige Fläche: prüfen, ob das im Original auch so ist
- [ ] 60 Bilder pro Sekunde als Zusatz prüfen
- [ ] IOP-RPC: Endfunktion nach einem Aufruf zum EE wird nicht aufgerufen (nur Warnung im Protokoll)
- [ ] Zuordnung der Sony-Bibliotheken durch den Analyzer stichprobenartig prüfen
- [ ] SPU2: Hall wird nicht nachgebildet, Stimmen werden linear statt gaußförmig interpoliert
- [ ] Bau aus dem Repository allein: `recompile.ps1` liest RAM-Abzüge (`work/dump1`, `work/fresh`) und `work/elf/td3_functions.csv`; Weg über `data/elf` des Launchers und eine Funktionsliste ohne Spieldaten fehlt
- [ ] Modell-/Streckenblöcke (PED, SHP ...) untersuchen

## Bekannte Einschränkungen
- Nur die japanische Strecke ist nativ über ein ganzes Rennen getestet, die europäische nur die ersten 45 Sekunden.
- Die Einheit der Vibrationsperiode ist geschätzt (`kPeriodBase`, `kPeriodUnit` in `td3_controls.cpp`). Der Gurtzug des Automaten wird nicht ausgegeben.
- Englisch: Im Ergebnis steht bei der Summe ein Dollarzeichen, im Rennen ein Yen-Zeichen. Das hängt an der Option `currency` oder liegt an Konamis Bild; nicht untersucht.
- Der Hintergrund des Launchers (`launcher/assets`) stammt aus Spielbildern und gehört nicht in ein öffentliches Repo.
- Fremde Last auf dem PC kann kurze Einbrüche mit Tonaussetzern auslösen.
- Emulator: Das Spiel schreibt in `emu/game/thrild3j.img` (Kalibrierung, Bestenlisten). Das Original-CHD bleibt unverändert.
- Emulator: Beim Start dauert der Netzwerkbildschirm etwa 30-60 s. Dafür muss in `PCSX2.ini` `[DEV9/Eth]` auf `Sockets` stehen, sonst hängt das Spiel dort. Der Launcher bindet den Emulator dabei an die Loopback-Schnittstelle (`loopbackAdapter` in `readout.cpp`): keine Firewall-Abfrage, kein Netzwerk nötig. Mit `Auto` fragt die Firewall nach.
- MSVC kann die Runtime nicht bauen, daher ClangCL mit `-msse4.1`.
- Der Fork ist archiviert (letzter Python-2-Stand: Februar 2023).
