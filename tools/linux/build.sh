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
rsync -a --delete "$root/linux" "$root/src" "$root/third_party" "$out/"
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
