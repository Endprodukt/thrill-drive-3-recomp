#!/bin/sh
# The Linux package after tools/linux/build.sh: <target folder>/Thrill-Drive-3-Recomp-linux64.tar.gz, without game data.
#   tools/linux/package.sh <folder with lib/> <target folder> [build folder]
set -e
root=$(readlink -f "$(dirname "$0")/../..")
deps=$(readlink -f "$1")
target=$(readlink -f "$2")
out=${3:-$HOME/td3linux}
name="Thrill Drive 3 Recomp"
work=$(mktemp -d)
mkdir -p "$work/$name/lib" "$work/$name/fonts" "$work/$name/licences" "$work/$name/roms" "$work/$name/data/launcher"
strip -o "$work/$name/Thrill Drive 3" "$out/build/ps2xRuntime/ps2EntryRunner"
strip -o "$work/$name/Thrill Drive 3 Launcher" "$out/launcher_bin"
chmod 755 "$work/$name/Thrill Drive 3" "$work/$name/Thrill Drive 3 Launcher"
sh "$root/tools/linux/make_setup_pak.sh" "$root/emu/dl/PCSX2-linux-QT-x64-AVX2-sha.b6fb42b.zip" "$work/$name/data/launcher/setup-linux.pak"
echo "These files belong into this folder: d44_jab_20050316.chd, thrild3j.zip, kpython2.zip, kek.bin, eks.bin, cks.bin. See README-Linux.txt." > "$work/$name/roms/put your files here.txt"
for lib in libSDL3.so.0 libwebp.so.7 libsharpyuv.so.0; do install -m 644 "$deps/lib/$lib" "$work/$name/lib/"; done
install -m 644 "$root"/third_party/fonts/*.ttf "$root/third_party/fonts/OFL.txt" "$work/$name/fonts/"
install -m 644 "$root/third_party/fonts/README.txt" "$work/$name/licences/fonts.txt"
install -m 644 "$root/release_files/README.txt" "$root/release_files/README-Linux.txt" "$root/recomplauncher.json" "$work/$name/"
install -m 644 "$root/tools/ext/PS2Recomp/LICENSE" "$work/$name/licences/PS2Recomp (GPL-3.0).txt"
install -m 644 "$root/third_party/SDL3/LICENSE.txt" "$work/$name/licences/SDL3.txt"
install -m 644 "$root/third_party/recompachievements/LICENSE" "$work/$name/licences/RecompAchievements.txt"
install -m 644 "$root/third_party/recompachievements/third_party/rcheevos/LICENSE" "$work/$name/licences/rcheevos.txt"
install -m 644 "$root/third_party/recompachievements/third_party/cjson/LICENSE" "$work/$name/licences/cJSON.txt"
install -m 644 "$out/deps/raylib-src/LICENSE" "$work/$name/licences/raylib.txt"
install -m 644 "$out/deps/rlimgui-src/LICENSE" "$work/$name/licences/rlImGui.txt"
install -m 644 "$out/deps/imgui-src/LICENSE.txt" "$work/$name/licences/Dear ImGui.txt"
install -m 644 "$root/release_files/LGPL.txt" "$work/$name/licences/LGPL.txt"
cat > "$work/$name/licences/PCSX2 and Qt.txt" <<'T'
data/launcher/setup-linux.pak (a ZIP archive) holds the needed files of an unchanged build (b6fb42b) of 987123879113's
fork of PCSX2, a separate program that the launcher runs once, at the first start.
PCSX2 is (C) the PCSX2 team, GPL-3.0 (its text: "PS2Recomp (GPL-3.0).txt"); source code: https://github.com/987123879113/pcsx2
Its libraries come from that build, unchanged: Qt 6 (LGPL-3.0, https://www.qt.io), SDL 2 (zlib licence) and libraries of
Ubuntu 20.04 (their licences and sources: https://packages.ubuntu.com/focal). You may replace them with your own builds.
stand_ins.so, libusb-1.0.so.0 and libOpenGL.so.0 are this project's own (tools/linux/stand_ins.c in the source code).
T
[ ! -f /usr/share/doc/libwebp7/copyright ] || install -m 644 /usr/share/doc/libwebp7/copyright "$work/$name/licences/libwebp.txt"
if find "$work" -iname '*.chd' -o -iname '*.elf' -o -iname '*.irx' -o -iname '*.afs' -o -iname '*.img' | grep .; then echo "game files in the package"; exit 1; fi
tar -C "$work" --owner=0 --group=0 -czf "$target/Thrill-Drive-3-Recomp-linux64.tar.gz" "$name"
# the names of the functions for crash reports of this package (tools/crash_names.py); stays here
nm -nC "$out/build/ps2xRuntime/ps2EntryRunner" > "$target/Thrill-Drive-3-Recomp-linux64.map"
rm -r "$work"
ls -l "$target/Thrill-Drive-3-Recomp-linux64.tar.gz"
