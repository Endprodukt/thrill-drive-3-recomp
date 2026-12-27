#!/bin/sh
# Builds the Linux program (docs/LINUX.md). Runs under Linux or WSL 2; the sources are copied into the Linux file system
# first, where the compiler reads them many times faster than on /mnt.
#   tools/linux/build.sh <folder with include/, lib/ and shaders/> [build folder] [jobs]
set -e
root=$(readlink -f "$(dirname "$0")/../..")
deps=$(readlink -f "$1")
out=${2:-$HOME/td3linux}
jobs=${3:-$(nproc)}
ps2=$root/tools/ext/PS2Recomp
mkdir -p "$out/deps"
rsync -a --delete --exclude /out --exclude .git --exclude /ps2xStudio --exclude /ps2xTest "$ps2/" "$out/PS2Recomp/"
rsync -a --delete "$root/linux" "$root/launcher" "$root/src" "$root/third_party" "$out/"
cp -u "$root/work/elf/iop_cpp/iop_blocks.cpp" "$out/iop_blocks.cpp"
set --
for name in raylib imgui rlimgui; do
    rsync -a --exclude .git "$ps2/out/deps-ninja/$name-src/" "$out/deps/$name-src/"
    set -- "$@" "-DFETCHCONTENT_SOURCE_DIR_$(echo $name | tr a-z A-Z)=$out/deps/$name-src"
done
CC=${CC:-clang-18} CXX=${CXX:-clang++-18} cmake -S "$out/PS2Recomp" -B "$out/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPS2X_BUILD_RECOMP=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_STUDIO=OFF -DPS2X_ENABLE_LTO=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF \
    -DPS2X_ENABLE_FFMPEG="${FFMPEG:-OFF}" "-DPS2X_IOP_BLOCKS=$out/iop_blocks.cpp" "-DTD3_LINUX_DIR=$out/linux" "-DTD3_LINUX_DEPS=$deps" \
    "-DTD3_RL_ACH_DIR=$out/third_party/recompachievements" "$@" > "$out/cmake.log" 2>&1 || { tail -30 "$out/cmake.log"; exit 1; }
ninja -C "$out/build" -k 0 -j "$jobs" ps2EntryRunner > "$out/build.log" 2>&1 || { grep -E "error|undefined" "$out/build.log" | sort | uniq -c | sort -rn | head -60; exit 1; }
echo "$out/build/ps2xRuntime/ps2EntryRunner"

# The launcher (launcher/, with its window in linux/launcher/): the sources of tools/build_launcher.ps1, GLFW out of raylib
imgui=$out/deps/imgui-src raylib=$out/deps/raylib-src/src obj=$out/launcher_obj
mkdir -p "$obj"
cat > "$obj/one.sh" <<EOF
o="$obj/\$(basename "\$1" .cpp).o"
[ "\$o" -nt "\$1" ] && [ -z "$FRESH" ] && [ -z "\$(find "$out/linux" "$out/launcher" "$out/src" -name '*.h' -newer "\$o")" ] && exit 0
exec ${CXX:-clang++-18} -std=c++20 -O2 -msse4.1 -DNDEBUG -DTD3_SRC_DIR="\"$out/src\"" -Wno-c++11-narrowing \
    -I"$out/linux" -I"$out/src" -I"$out/linux/win32" -I"$out/PS2Recomp/ps2xRuntime/include" -I"$imgui" -I"$imgui/backends" -I"$deps/include" \
    -I"$raylib/external" -I"$raylib/external/glfw/include" -I"$raylib" -c "\$1" -o "\$o"
EOF
runtime=$out/PS2Recomp/ps2xRuntime/src/lib
for name in td3_settings td3_menu td3_console_ui td3_texdump td3_controls_page td3_outputs td3_link td3_room td3_waitroom td3_reach td3_tunnel td3_controls td3_ffb_telemetry td3_telemetry td3_devices td3_sdl_pads; do
    printf '%s\0' "$out/src/$name.cpp"
done > "$obj/sources"
printf '%s\0' "$out"/launcher/*.cpp "$out/linux/launcher/window.cpp" "$out/linux/base.cpp" "$out/linux/keys.cpp" "$out/linux/net.cpp" "$out/linux/input.cpp" "$out/linux/resources.cpp" \
    "$runtime/ps2_host_video.cpp" "$runtime/ps2_host_video_glfw.cpp" "$imgui/imgui.cpp" "$imgui/imgui_draw.cpp" "$imgui/imgui_tables.cpp" "$imgui/imgui_widgets.cpp" \
    "$imgui/backends/imgui_impl_glfw.cpp" "$imgui/backends/imgui_impl_opengl3.cpp" >> "$obj/sources"
xargs -0 -n 1 -P "$jobs" sh "$obj/one.sh" < "$obj/sources" > "$out/launcher.log" 2>&1 || { grep -E "error" "$out/launcher.log" | head -60; exit 1; }
${CXX:-clang++-18} -o "$out/launcher_bin" "$obj"/*.o "$(find "$out/build" -name libraylib.a | head -1)" "$deps/lib/libSDL3.so.0" -lGL -lX11 -ldl -lpthread \
    -static-libstdc++ -static-libgcc "-Wl,--no-as-needed,--disable-new-dtags,-rpath,\$ORIGIN/lib" >> "$out/launcher.log" 2>&1 || { grep -E "undefined|error" "$out/launcher.log" | sort | uniq | head -40; exit 1; }
echo "$out/launcher_bin"
