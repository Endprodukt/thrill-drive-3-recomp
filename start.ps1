# Öffnet den Launcher von Thrill Drive 3; -Direct startet das Spiel gleich mit den gespeicherten Einstellungen.
# Voraussetzung: tools/recompile.ps1 und tools/build_launcher.ps1 sind einmal durchgelaufen.
param([switch]$Direct)
$exe = "$PSScriptRoot\tools\ext\PS2Recomp\out\ninja\ps2xRuntime\ps2EntryRunner.exe"
if (-not (Test-Path $exe)) { throw 'Noch nicht gebaut: zuerst tools\recompile.ps1 ausführen' }
$launcher = "$PSScriptRoot\Thrill Drive 3 Launcher.exe"
if (-not $Direct -and (Test-Path $launcher)) {
    Start-Process $launcher
    return
}
New-Item -ItemType Directory -Force "$PSScriptRoot\work\save" | Out-Null
Start-Process $exe -ArgumentList 'td3.elf' -WorkingDirectory "$PSScriptRoot\work\elf"
