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
mkdir -p "$work/$name/lib" "$work/$name/fonts" "$work/$name/licences"
strip -o "$work/$name/Thrill Drive 3" "$out/build/ps2xRuntime/ps2EntryRunner"
chmod 755 "$work/$name/Thrill Drive 3"
for lib in libSDL3.so.0 libwebp.so.7 libsharpyuv.so.0; do install -m 644 "$deps/lib/$lib" "$work/$name/lib/"; done
install -m 644 "$root"/third_party/fonts/*.ttf "$root/third_party/fonts/OFL.txt" "$work/$name/fonts/"
install -m 644 "$root/third_party/fonts/README.txt" "$work/$name/licences/fonts.txt"
install -m 644 "$root/release_files/README.txt" "$root/release_files/README-Linux.txt" "$work/$name/"
install -m 644 "$root/tools/ext/PS2Recomp/LICENSE" "$work/$name/licences/PS2Recomp (GPL-3.0).txt"
install -m 644 "$root/third_party/SDL3/LICENSE.txt" "$work/$name/licences/SDL3.txt"
install -m 644 "$root/third_party/recompachievements/LICENSE" "$work/$name/licences/RecompAchievements.txt"
install -m 644 "$root/third_party/recompachievements/third_party/rcheevos/LICENSE" "$work/$name/licences/rcheevos.txt"
install -m 644 "$root/third_party/recompachievements/third_party/cjson/LICENSE" "$work/$name/licences/cJSON.txt"
install -m 644 "$out/deps/raylib-src/LICENSE" "$work/$name/licences/raylib.txt"
install -m 644 "$out/deps/rlimgui-src/LICENSE" "$work/$name/licences/rlImGui.txt"
install -m 644 "$out/deps/imgui-src/LICENSE.txt" "$work/$name/licences/Dear ImGui.txt"
[ ! -f /usr/share/doc/libwebp7/copyright ] || install -m 644 /usr/share/doc/libwebp7/copyright "$work/$name/licences/libwebp.txt"
if find "$work" -iname '*.chd' -o -iname '*.elf' -o -iname '*.irx' -o -iname '*.afs' -o -iname '*.img' | grep .; then echo "game files in the package"; exit 1; fi
tar -C "$work" --owner=0 --group=0 -czf "$target/Thrill-Drive-3-Recomp-linux64.tar.gz" "$name"
rm -r "$work"
ls -l "$target/Thrill-Drive-3-Recomp-linux64.tar.gz"
