# Stellt das Release-Paket zusammen: release\Thrill Drive 3 Recomp\
#   -Public: zum Weitergeben, mit source.zip im Ordner (verlangt die GPL) und dem Ganzen als ZIP daneben
# Voraussetzung: tools/recompile.ps1 und tools/build_launcher.ps1 sind durchgelaufen. Spieldaten kommen nie hinein.
param([switch]$Public)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$ps2 = "$PSScriptRoot\ext\PS2Recomp"
$bin = "$ps2\out\ninja\ps2xRuntime"
$deps = "$ps2\out\deps-ninja"
$name = 'Thrill Drive 3 Recomp'
$out = "$root\release\$name"
if (Test-Path $out) { throw "$out gibt es schon. Bitte zuerst umbenennen oder löschen (darin können Spielstände liegen)." }
New-Item -ItemType Directory -Force "$out\roms" | Out-Null

Copy-Item "$bin\ps2EntryRunner.exe" "$out\Thrill Drive 3.exe"
Copy-Item "$root\Thrill Drive 3 Launcher.exe", "$root\third_party\SDL3\bin\SDL3.dll", "$root\release_files\README.txt", "$root\recomplauncher.json" $out
# Nur die DLLs, die das Spiel wirklich lädt: FFmpeg für die Videos und was FFmpeg braucht
foreach ($dll in 'avcodec-61', 'avutil-59', 'swresample-5', 'swscale-8', 'zlib1', 'libwebp', 'libwebpmux', 'libsharpyuv', 'jxl', 'jxl_threads', 'jxl_cms',
    'brotlienc', 'brotlidec', 'brotlicommon') { Copy-Item "$bin\$dll.dll" $out }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory | Select-Object -Last 1
foreach ($dll in 'vcruntime140', 'vcruntime140_1', 'msvcp140') { Copy-Item "$($crt.FullName)\$dll.dll" $out }
[IO.File]::WriteAllText("$out\roms\put your files here.txt", "These files belong into this folder: d44_jab_20050316.chd, thrild3j.zip, kpython2.zip, kek.bin, eks.bin, cks.bin. See README.txt.`r`n")

# Der PCSX2-Fork, der die Programmdateien beim ersten Start aus den Dateien des Nutzers liest (launcher/readout.cpp).
# Aus dem unveränderten Build, nur die Dateien, die dieser eine Lauf braucht (tools/make_setup_pak.py), als eine Datei:
# der Launcher packt sie für den Lauf aus und räumt danach wieder auf. Nie aus einem benutzten Ordner.
New-Item -ItemType Directory -Force "$out\data\launcher" | Out-Null
python "$root\tools\make_setup_pak.py" "$root\emu\dl\PCSX2-windows-Qt-x64-AVX2-sha.b6fb42b.zip" "$out\data\launcher\setup.pak"
if ($LASTEXITCODE -ne 0) { throw 'setup.pak konnte nicht gebaut werden' }

# Lizenzen
$text = [Text.StringBuilder]::new()
[void]$text.AppendLine(@'
Thrill Drive 3 Recomp - licences
================================

Thrill Drive 3, (C) 2005 Konami, belongs to its owner, with all rights to the game, its name and its artwork. No
sounds, game data or program files of the game are part of this package; the launcher's logo and the loading picture show
Konami's logo and flyer. "Thrill Drive 3.exe" holds the game's program in recompiled
form; it is the game's code and remains its owner's.

The runtime is based on PS2Recomp (GPL-3.0). Its changes and the rest of this project's source code are @SOURCE@.
The controls pages come from the MidV Recomp.

The file data\launcher\setup.pak (a ZIP archive) holds the needed files of an unchanged build (b6fb42b) of 987123879113's fork of PCSX2, a separate program that the
launcher runs once. PCSX2 is (C) the PCSX2 team, GPL-3.0 (text below, at PS2Recomp); source code:
https://github.com/987123879113/pcsx2. It uses Qt 6 (LGPL-3.0, https://www.qt.io, unchanged DLLs).
'@)
$parts = @(
    @('PS2Recomp  https://github.com/ran-j/PS2Recomp', "$ps2\LICENSE"),
    @('raylib 5.5 (with GLFW, miniaudio, dr_libs, stb, sinfl)  https://github.com/raysan5/raylib', "$deps\raylib-src\LICENSE"),
    @('rlImGui  https://github.com/raylib-extras/rlImGui', "$deps\rlimgui-src\LICENSE"),
    @('Dear ImGui  https://github.com/ocornut/imgui', "$deps\imgui-src\LICENSE.txt"),
    @('Recomp Achievements (rl-achievements)  https://github.com/elripalda/RecompAchievements', "$root\third_party\recompachievements\LICENSE"),
    @('rcheevos  https://github.com/RetroAchievements/rcheevos', "$root\third_party\recompachievements\third_party\rcheevos\LICENSE"),
    @('cJSON  https://github.com/DaveGamble/cJSON', "$root\third_party\recompachievements\third_party\cjson\LICENSE"),
    @('SDL3  https://www.libsdl.org', "$root\third_party\SDL3\LICENSE.txt"))
foreach ($p in $parts) { [void]$text.AppendLine("`r`n" + '-' * 100 + "`r`n" + $p[0] + "`r`n" + '-' * 100 + "`r`n" + [IO.File]::ReadAllText($p[1])) }
[void]$text.AppendLine("`r`n" + '-' * 100 + "`r`nFFmpeg 7.1 and the libraries it uses (LGPL build, unchanged, as separate DLLs)`r`nhttps://github.com/System233/ffmpeg-msvc-prebuilt  n7.1-241205`r`nFFmpeg: LGPL 2.1 or later, https://ffmpeg.org/legal.html; zlib: zlib licence; libwebp, libjxl: BSD-3-Clause; Brotli: MIT.`r`nYou may replace these DLLs with your own builds. The text of the LGPL is in LGPL.txt.`r`n" + '-' * 100)
$where = if ($Public) { 'in source.zip' } else { 'kept in the project folder (this copy is for private use)' }
[IO.File]::WriteAllText("$out\LICENSES.txt", ($text.ToString().Replace('@SOURCE@', $where) -replace "`r?`n", "`r`n"))
Copy-Item "$root\release_files\LGPL.txt" $out
# Hintergrund des Launchers: aus Spielbildern, nur für das eigene Paket (nicht veröffentlichen)
New-Item -ItemType Directory -Force "$out\data\launcher" | Out-Null
if (-not $Public) { Copy-Item "$root\launcher\assets\background.png" "$out\data\launcher" }

# Quelltext: nur Selbstgeschriebenes und der Patch, nichts aus dem Spiel
if ($Public) {
    $src = "$root\work\source"
    if (Test-Path $src) { Remove-Item $src -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory -Force "$src\launcher", "$src\tools" | Out-Null
    Copy-Item "$root\src", "$root\patches", "$root\docs", "$root\release_files", "$root\third_party", "$root\linux", "$root\start.ps1" $src -Recurse
    Copy-Item "$root\launcher\*.cpp", "$root\launcher\*.h", "$root\launcher\*.rc", "$root\launcher\*.png" "$src\launcher"
    Copy-Item "$root\tools\*.ps1", "$root\tools\*.py", "$root\tools\*.sh" "$src\tools"
    Copy-Item "$root\tools\vu1_recomp", "$root\tools\linux" "$src\tools" -Recurse
    Compress-Archive "$src\*" "$out\source.zip"
    Remove-Item $src -Recurse -Force -Confirm:$false
}

# Sicherung: keine Spieldateien im Paket
$bad = Get-ChildItem $out -Recurse -File | Where-Object { $_.Extension -in '.chd', '.elf', '.irx', '.afs', '.img', '.adx', '.pdb' -or $_.Name -match '^(ps2-|ps2_|kek|eks|cks|civ|ds2430)' }
if ($bad) { throw "Spieldateien im Paket: $($bad.FullName -join ', ')" }
# Namen der Funktionen zu Absturzmeldungen aus diesem Paket (tools/crash_names.py); bleibt hier, kommt nicht ins Paket
Copy-Item "$bin\ps2EntryRunner.map" "$root\release\Thrill-Drive-3-Recomp-win64.map"
$zip = "$root\release\Thrill-Drive-3-Recomp-win64.zip"
if (Test-Path $zip) { Remove-Item $zip -Confirm:$false }
if ($Public) { Compress-Archive $out $zip; $zip }
$out
