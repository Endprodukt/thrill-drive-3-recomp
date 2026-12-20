# PS2-Recomp-Referenzprojekte

Stand: 2026-12-20. Quelle: Doku der Projekte selbst. Nichts davon wurde hier gebaut oder gespielt.

| Projekt | Reife laut Projekt | EE | VU1 | GS (Grafik) | IOP/Sound |
|---|---|---|---|---|---|
| [Urban Reign](https://github.com/thiagordsfx/urban-reign-recomp) | v1.4.1, Beta, 60 fps | PS2Recomp | Runtime | PCSX2-Renderer als Bibliothek | Original-IRX im Emulator `ps2xIOP` |
| [Twisted Metal: Black](https://github.com/TheBozos/TMB_Recomp) | spielbar, volle Geschwindigkeit | eigene BozoEngine | nativ ersetzt | nativ (OpenGL) | nativ ersetzt |
| [God of War](https://github.com/Vnnc1/gow-native-pc) | v0.6.1, meistgeladen im Vergleich | PS2Recomp | aufgezeichnet, vorab kompiliert, sonst Interpreter | OpenGL | IRX vorab kompiliert |
| [Rogue Galaxy](https://github.com/victor-takai/rogue-galaxy-recomp) | v0.4.1, nicht komplett durchgespielt | PS2Recomp | vorab kompiliert | nativer Renderer, GS-Nachbildung als Rückfall | eigene Runtime |
| [Killzone](https://github.com/drakolordx7/KillzoneRecomp) | v0.1.7, aufgegeben | PS2Recomp | PCSX2 microVU | PCSX2-Renderer | Runtime |
| [ps2-native-recomp](https://github.com/exoteric33/ps2-native-recomp) | 87 Spiele getestet, God of War II durchgespielt | eigener Übersetzer | vorab kompiliert, sonst Interpreter | WebGPU-Compute | IRX interpretiert |

Rennspiele auf ps2-native-recomp: Gran Turismo 4 (ganzes Rennen), Auto Modellista, [Midnight Club II](https://github.com/jcoker85/MC2Recomp).

## Für uns übernommen
1. Grafik nicht selbst schreiben: PCSX2-GS einbinden, native Teile erst später.
2. VU1-Programme im Testlauf aufzeichnen und vorab kompilieren, oder microVU nutzen.
3. Original-IRX zuerst im IOP-Emulator laufen lassen. P2IO/ACIO dort als USB-Gerät bzw. auf RPC-Ebene ersetzen.
4. Fehlende Sprungziele in automatischen Testläufen sammeln und neu übersetzen.
5. Änderungen als Hooks pro Funktion, generierten Code nie von Hand bearbeiten.
6. Bildvergleich gegen den Emulator als feste Regression.

## MWo3-Overlays
Rogue Galaxy nutzt dasselbe Metrowerks-Schema. Unabhängige Beschreibungen bestätigen die Feldfolge in `app.bin.info`:
[VP2S_Recomp](https://github.com/TheBozos/VP2S_Recomp/blob/HEAD/docs/AUDIT.md), [Outbreak-decomp](https://github.com/GalaxyNostalgia/Outbreak-decomp/blob/HEAD/docs/LAYOUT.md).
Der Header steht auch im Speicher an der Ladeadresse. Der Code beginnt dahinter (0x40 oder 0x80 Bytes, je nach Spiel; bei uns prüfen).

**Folge:** `app.bin` ist ein Overlay, kein eigenständiges Programm. Vermutlich ruft es ein residentes Hauptprogramm unterhalb von 0x300000 auf.
Deshalb den gesamten EE-RAM sichern und beide Teile übersetzen.

## Runtime-Alternative
PS2Recomp-Fixer (Hauptwahl siehe unten): bündelt PCSX2-GS, microVU, SPU2, IOP-Emulator und Overlay-Unterstützung. Gegenprobe: ps2-native-recomp.
Für den Fixer spricht die Technik, dagegen die geringe Verbreitung (11 Sterne).

## RecompLauncher (Stand 2026-12-20)
[RecompLauncher](https://github.com/elripalda/RecompLauncher) ist Katalog und Installer, kein Recompiler. Im Katalog: 3611 Einträge, davon 272 für PS2 (266 mit Versionsangabe).
Ein Projekt beschreibt sich per `recomplauncher.json` (Eingabedateien, Build-Schritt, Start, Einstellungen, Speicherstände).

| Weg | Beispiele | Für uns |
|---|---|---|
| Statische Recompilation plus Runtime | [GT4Recomp](https://github.com/moesuito/gt4-staticrecomp), [F1 06](https://github.com/KevinL50-sysadmin/F1-06-PC), [GTA VCS](https://github.com/gothamor/gta-vcs-recomp) | ja |
| Dekompilation plus nativer Port | [Downhill Domination](https://github.com/skuza-oss/downhill-revived) (97 % dekompiliert), [Tenkaichi 3](https://github.com/z3xox/Tenkaichi3Decomp) | später, nur einzelne Funktionen |
| Engine-Neuimplementierung | [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) | nein |

### Direkte Vorbilder
- **[Vampire Night Recomp](https://github.com/davidptrssvea/Vampire-Night-Recomp)**: PS2-Arcade (Namco System 246). Nimmt Dongle-Image, CHD und Board-BIOS des Nutzers, übersetzt beim Setup lokal. Basis: PS2Recomp `ccc1655`, KillzoneRecomp `23bcab5`, PCSX2 `646df006`, jeweils mit Patches. Eigene Build-Schritte für Overlays.
- **[konami-viper-recomp](https://github.com/spita90/konami-viper-recomp)**: Thrill Drive 2 und GTI Club 2. Andere CPU (PowerPC), aber gleiches Bedienkonzept: MAME-Sets per SHA1 geprüft, ein JSON-Profil pro Spiel, Classic-/Enhanced-Modus, automatische Lenkrad-Kalibrierung, Force Feedback. Lizenz vor Code-Übernahme klären (GitHub: NOASSERTION).

### Änderung der Runtime-Entscheidung
Erste Wahl ist jetzt die Kombination aus Vampire Night (PS2Recomp + PCSX2-GS + microVU), weil sie ein PS2-Arcade-Spiel nachweislich trägt. PS2Recomp-Fixer bleibt die Alternative.
