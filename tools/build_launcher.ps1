# Baut "Thrill Drive 3 Launcher.exe" im Projektordner. Voraussetzung: tools/recompile.ps1 hat einmal konfiguriert (ImGui, stb).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$ps2 = Join-Path $PSScriptRoot 'ext\PS2Recomp'
$deps = "$ps2\out\deps-ninja"
$obj = "$root\work\launcher"
New-Item -ItemType Directory -Force $obj | Out-Null
. "$PSScriptRoot\vsenv.ps1"

$imgui = "$deps\imgui-src"
$sources = @("$root\launcher\main.cpp", "$root\launcher\disc.cpp", "$root\launcher\readout.cpp", "$root\src\td3_settings.cpp", "$root\src\td3_menu.cpp", "$root\src\td3_console_ui.cpp", "$root\src\td3_texdump.cpp", "$root\src\td3_controls_page.cpp", "$root\src\td3_outputs.cpp", "$root\src\td3_link.cpp", "$root\src\td3_room.cpp", "$root\src\td3_waitroom.cpp", "$root\src\td3_reach.cpp", "$root\src\td3_tunnel.cpp", "$root\launcher\room_page.cpp",
    "$root\src\td3_controls.cpp", "$root\src\td3_ffb_telemetry.cpp", "$root\src\td3_telemetry.cpp", "$root\src\td3_devices.cpp", "$root\src\td3_sdl_pads.cpp", "$ps2\ps2xRuntime\src\lib\ps2_host_video.cpp",
    "$imgui\imgui.cpp", "$imgui\imgui_draw.cpp", "$imgui\imgui_tables.cpp", "$imgui\imgui_widgets.cpp",
    "$imgui\backends\imgui_impl_win32.cpp", "$imgui\backends\imgui_impl_opengl3.cpp")
$includes = @("$root\src", "$ps2\ps2xRuntime\include", $imgui, "$imgui\backends", "$root\third_party\SDL3\include", "$deps\raylib-src\src\external") | ForEach-Object { "/I$_" }
# Symbol und Logo, sobald beide Bilder da sind; sonst zeigt der Launcher einen Textkopf
$resources = @()
if ((Test-Path "$root\src\td3_icon.ico") -and (Test-Path "$root\src\td3_logo.png")) {
    rc /nologo "/fo$obj\launcher.res" "$root\launcher\launcher.rc"
    if ($LASTEXITCODE) { throw 'Symbol und Logo des Launchers fehlgeschlagen' }
    $resources = @("$obj\launcher.res")
}
clang-cl /nologo /std:c++20 /O2 /MT /EHsc /utf-8 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD "-msse4.1" @includes @sources "/Fo$obj/" "/Fe$root\Thrill Drive 3 Launcher.exe" `
    @resources /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comdlg32.lib opengl32.lib shell32.lib dwmapi.lib advapi32.lib iphlpapi.lib
if ($LASTEXITCODE) { throw 'Build des Launchers fehlgeschlagen' }
Copy-Item "$root\third_party\SDL3\bin\SDL3.dll" $root -Force
"$root\Thrill Drive 3 Launcher.exe"
