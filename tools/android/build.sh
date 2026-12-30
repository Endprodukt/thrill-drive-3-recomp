#!/bin/sh
# Baut die Android-App (docs/ANDROID.md) unter Linux, WSL oder macOS. Der erzeugte C++-Code und PS2Recomp müssen vom
# Windows-Bau schon da sein (tools/recompile.ps1).
#   ANDROID_HOME=<SDK> tools/android/build.sh [weitere Gradle-Angaben, z. B. -Ptd3Abis=arm64-v8a,x86_64]
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
ps2=$root/tools/ext/PS2Recomp sdl=$root/tools/ext/SDL3
[ -n "$ANDROID_HOME" ] || { echo "ANDROID_HOME fehlt (Ordner des Android-SDK)"; exit 1; }
grep -q TD3_ANDROID_DIR "$ps2/ps2xRuntime/CMakeLists.txt" || { echo "PS2Recomp ist älter als patches/ps2recomp.patch: zuerst sh tools/update_ps2recomp.sh"; exit 1; }
[ -d "$root/work/elf/cpp" ] || { echo "work/elf/cpp fehlt: zuerst tools/recompile.ps1"; exit 1; }
[ -f "$sdl/CMakeLists.txt" ] || git clone --depth 1 --branch release-3.4.10 https://github.com/libsdl-org/SDL.git "$sdl"
python3 "$root/tools/sync_runner.py" "$root/work/elf/cpp" "$root/src" "$ps2/ps2xRuntime"
cd "$root/android"
sh ./gradlew :app:assembleRelease "$@"
cp app/build/outputs/apk/release/app-release.apk "$root/work/Thrill-Drive-3-Recomp.apk"
echo "$root/work/Thrill-Drive-3-Recomp.apk"
