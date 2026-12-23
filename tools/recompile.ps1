# RAM-Abzüge -> ELF -> C++ -> native EXE. Voraussetzung: tools/build_ps2recomp.ps1 ist gelaufen.
#   -SkipTranslate: nur src/ neu einbinden und bauen (schnell)
param([switch]$NoBuild, [switch]$SkipTranslate)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$ps2 = Join-Path $PSScriptRoot 'ext\PS2Recomp'
$elf = Join-Path $root 'work\elf'
$utf8 = New-Object System.Text.UTF8Encoding($false)

. "$PSScriptRoot\vsenv.ps1"
$out = "$ps2\out\ninja"
if (-not (Test-Path "$out\build.ninja")) {
    cmake -S $ps2 -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
        "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /EHsc -msse4.1" "-DCMAKE_EXE_LINKER_FLAGS=/DEBUG" "-DFETCHCONTENT_BASE_DIR=$ps2\out\deps-ninja" `
        -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_ENABLE_LTO=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF | Out-File "$elf\cmake.log" -Encoding utf8
    if ($LASTEXITCODE) { throw "cmake-Konfiguration fehlgeschlagen, siehe $elf\cmake.log" }
}
cmake --build $out --target ps2_recomp ps2_analyzer | Out-File "$elf\build.log" -Encoding utf8
if ($LASTEXITCODE) { throw "Build der Werkzeuge fehlgeschlagen, siehe $elf\build.log" }

if (-not $SkipTranslate) {
python "$PSScriptRoot\make_elf.py" "$root\work\dump1\ee.bin" "$root\work\fresh\overlay.bin" $elf
if ($LASTEXITCODE) { throw 'make_elf fehlgeschlagen' }

# Der Analyzer erkennt Sony-Bibliotheken und Sprungtabellen; Funktionsgrenzen kommen aus unserer CSV.
& "$ps2\out\ninja\ps2xAnalyzer\ps2_analyzer.exe" "$elf\td3.elf" "$elf\analyzer.toml" | Out-File "$elf\analyzer.log" -Encoding utf8
if ($LASTEXITCODE) { throw 'Analyzer fehlgeschlagen' }
$d = $elf.Replace('\', '/')
$t = [IO.File]::ReadAllText("$elf\analyzer.toml")
$t = $t -replace '(?m)^input = .*$', "input = `"$d/td3.elf`""
$t = $t -replace '(?m)^output = .*$', "output = `"$d/cpp`""
$t = $t -replace '(?m)^ghidra_output = .*$', "ghidra_output = `"$d/td3_functions.csv`""
# Die Ersatzfunktionen der Runtime lesen double-Argumente aus f12, das Spiel übergibt sie aber in a0 (Soft-Float).
$t = $t -replace '(?m)^\s*"(atan|ceil|cos|fabs|floor|sin|tan|__ieee754_rem_pio2f|__kernel_cosf|__kernel_sinf)@0x[0-9A-F]+",\r?\n', ''
[IO.File]::WriteAllText("$elf\td3.toml", $t, $utf8)

if (Test-Path "$elf\cpp") { Remove-Item "$elf\cpp" -Recurse -Force -Confirm:$false }
& "$ps2\out\ninja\ps2xRecomp\ps2_recomp.exe" "$elf\td3.toml" | Out-File "$elf\recomp.log" -Encoding utf8
if ($LASTEXITCODE) { throw 'Recompiler fehlgeschlagen' }
"$((Get-ChildItem "$elf\cpp" -Filter *.cpp).Count) C++-Dateien"
if ($NoBuild) { return }
}

# Auch die Mikroprogramme der Vektoreinheit VU1 werden vorab übersetzt.
& "$PSScriptRoot\vu1_recomp.ps1" "$elf\td3.elf" "$elf\cpp" | Out-File "$elf\vu1_recomp.log" -Encoding utf8

# Ebenso die drei IOP-Module (Ton, Dateien), an den Adressen, an die sie die Runtime lädt. Fehlen sie, laufen sie im Interpreter.
$iop = "$elf\iop_cpp\iop_blocks.cpp"
if ((Test-Path "$elf\iop\libsd.irx") -and (Test-Path "$elf\iop\cri_adxi.irx") -and (Test-Path "$elf\iop\korgivag.irx")) {
    New-Item -ItemType Directory -Force "$elf\iop_cpp" | Out-Null
    python "$PSScriptRoot\iop_recomp.py" "$iop.new" "$elf\iop\libsd.irx@10000" "$elf\iop\cri_adxi.irx@15a00" "$elf\iop\korgivag.irx@2c400" | Out-File "$elf\iop_recomp.log" -Encoding utf8
    if ($LASTEXITCODE) { throw "IOP-Übersetzung fehlgeschlagen, siehe $elf\iop_recomp.log" }
    # nur bei geändertem Inhalt ersetzen, sonst würde jedes Mal alles neu gebaut
    if ((Test-Path $iop) -and (Get-FileHash $iop).Hash -eq (Get-FileHash "$iop.new").Hash) { Remove-Item "$iop.new" } else { Move-Item "$iop.new" $iop -Force }
    if (-not (Select-String -Path "$out\CMakeCache.txt" -Pattern 'PS2X_IOP_BLOCKS:FILEPATH=.+' -Quiet)) {
        cmake $out "-DPS2X_IOP_BLOCKS=$($iop.Replace('\', '/'))" | Out-File "$elf\cmake.log" -Encoding utf8
        if ($LASTEXITCODE) { throw "cmake-Konfiguration fehlgeschlagen, siehe $elf\cmake.log" }
    }
}

# PS2Recomp erwartet den erzeugten Code in seinem runner-Ordner.
python "$PSScriptRoot\sync_runner.py" "$elf\cpp" "$root\src" "$ps2\ps2xRuntime"
if ($LASTEXITCODE) { throw 'Kopieren fehlgeschlagen' }

cmake --build $out --target ps2EntryRunner | Out-File "$elf\build.log" -Encoding utf8
if ($LASTEXITCODE) { throw "Build fehlgeschlagen, siehe $elf\build.log" }
"$out\ps2xRuntime\ps2EntryRunner.exe"
