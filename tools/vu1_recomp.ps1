# Übersetzt die VU1-Mikroprogramme der ELF nach C++: vu1_recomp.ps1 <ELF> <Ausgabeordner>
param([Parameter(Mandatory)][string]$Elf, [Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\vsenv.ps1"
$ps2 = "$PSScriptRoot\ext\PS2Recomp"
$rt = "$ps2\ps2xRuntime"
$bin = "$ps2\out\vu1_recomp"
$src = "$PSScriptRoot\vu1_recomp\vu1_recomp.cpp"
$vu = "$rt\src\lib\vu"
$exe = "$bin\vu1_recomp.exe"
$deps = @($src) + (Get-ChildItem "$vu\*", "$rt\include\runtime\ps2_vu1*.h" -File).FullName
$newest = ($deps | ForEach-Object { (Get-Item $_).LastWriteTimeUtc } | Measure-Object -Maximum).Maximum
if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTimeUtc -lt $newest) {
    New-Item -ItemType Directory -Force $bin | Out-Null
    clang-cl /nologo -std:c++20 -MD /O2 /EHsc /DNDEBUG /arch:AVX2 `
        "/I$rt\include" "/I$rt\src" "/I$rt\src\lib" "/I$vu" "/I$ps2\ps2xIOP\include" "/Fo$bin/" `
        $src "$vu\ps2_vu1_core.cpp" "$vu\ps2_vu1_lower.cpp" "$vu\ps2_vu1_upper.cpp" "/Fe:$exe" | Out-File "$bin\build.log" -Encoding utf8
    if (-not (Test-Path $exe)) { throw "Build von vu1_recomp fehlgeschlagen, siehe $bin\build.log" }
}
& $exe $Elf "$OutDir\vu1_programs.cpp"
if ($LASTEXITCODE) { throw 'VU1-Übersetzung fehlgeschlagen' }
