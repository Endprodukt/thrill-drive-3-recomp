# Baut PS2Recomp (Revision ccc1655, wie Vampire Night Recomp). MSVC scheitert an Clang-Syntax in der Runtime, daher ClangCL.
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'ext\PS2Recomp'
if (-not (Test-Path $src)) {
    git clone https://github.com/ran-j/PS2Recomp.git $src
    if ($LASTEXITCODE) { throw 'git clone fehlgeschlagen' }
    git -C $src checkout ccc1655f4fe015b1615eb1a5d63e15acf6d69561
    if ($LASTEXITCODE) { throw 'git checkout fehlgeschlagen' }
    git -C $src submodule update --init --recursive
    if ($LASTEXITCODE) { throw 'git submodule fehlgeschlagen' }
    git -C $src apply --whitespace=nowarn "$PSScriptRoot\..\patches\ps2recomp.patch"
    if ($LASTEXITCODE) { throw 'Patch fehlgeschlagen' }
}
cmake -S $src -B "$src\out\clang" -G 'Visual Studio 17 2022' -A x64 -T ClangCL -DPS2X_BUILD_STUDIO=OFF "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /EHsc -msse4.1" "-DFETCHCONTENT_BASE_DIR=$src\out\deps"
if ($LASTEXITCODE) { throw 'cmake-Konfiguration fehlgeschlagen' }
cmake --build "$src\out\clang" --config Release --parallel
if ($LASTEXITCODE) { throw 'Build fehlgeschlagen' }
