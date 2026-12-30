# Baut die Android-App (docs/ANDROID.md). Voraussetzung: tools/recompile.ps1 ist gelaufen, Android Studio ist installiert.
#   tools\build_android.ps1 [-Abis arm64-v8a,x86_64] [-Install]      -Install: danach per USB aufs Gerät
param([string]$Abis = 'arm64-v8a', [switch]$Install)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$ps2 = "$PSScriptRoot\ext\PS2Recomp"
$sdl = "$PSScriptRoot\ext\SDL3"

if (-not $env:ANDROID_HOME) { $env:ANDROID_HOME = "$env:LOCALAPPDATA\Android\Sdk" }
if (-not (Test-Path $env:ANDROID_HOME)) { throw "Kein Android-SDK in $env:ANDROID_HOME. Android Studio installieren oder ANDROID_HOME setzen." }
if (-not $env:JAVA_HOME) {
    $jbr = "$env:ProgramFiles\Android\Android Studio\jbr"
    if (Test-Path $jbr) { $env:JAVA_HOME = $jbr }
}
if (-not (Select-String -Path "$ps2\ps2xRuntime\CMakeLists.txt" -Pattern 'TD3_ANDROID_DIR' -Quiet)) {
    throw 'PS2Recomp ist älter als patches/ps2recomp.patch: zuerst "sh tools/update_ps2recomp.sh" (Git Bash)'
}
if (-not (Test-Path "$root\work\elf\cpp")) { throw 'work\elf\cpp fehlt: zuerst tools\recompile.ps1' }
if (-not (Test-Path "$sdl\CMakeLists.txt")) {
    git clone --depth 1 --branch release-3.4.10 https://github.com/libsdl-org/SDL.git $sdl
    if ($LASTEXITCODE) { throw 'git clone von SDL3 fehlgeschlagen' }
}
python "$PSScriptRoot\sync_runner.py" "$root\work\elf\cpp" "$root\src" "$ps2\ps2xRuntime"
if ($LASTEXITCODE) { throw 'Kopieren fehlgeschlagen' }

Push-Location "$root\android"
try {
    & .\gradlew.bat ':app:assembleRelease' "-Ptd3Abis=$Abis"
    if ($LASTEXITCODE) { throw 'Bau der App fehlgeschlagen' }
} finally { Pop-Location }
$apk = "$root\work\Thrill-Drive-3-Recomp.apk"
Copy-Item "$root\android\app\build\outputs\apk\release\app-release.apk" $apk -Force
if ($Install) {
    & "$env:ANDROID_HOME\platform-tools\adb.exe" install -r $apk
    if ($LASTEXITCODE) { throw 'Installieren fehlgeschlagen (USB-Debugging an? Gerät bestätigt?)' }
}
$apk
