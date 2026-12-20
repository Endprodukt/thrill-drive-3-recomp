#!/bin/sh
# Sichert die Änderungen an PS2Recomp nach patches/ps2recomp.patch, ohne den aus dem Spiel erzeugten Code.
cd "$(dirname "$0")/.." && mkdir -p patches || exit 1
p=tools/ext/PS2Recomp
new=$(git -C $p ls-files --others --exclude-standard | grep -v '^ps2xRuntime/include/\(td3_.*\.h\|SDL3/.*\)$')
[ -z "$new" ] || git -C $p add -N $new
git -C $p diff --binary -- . ':!ps2xRuntime/src/runner' 2>/dev/null > patches/ps2recomp.patch
[ -z "$new" ] || git -C $p reset -q -- $new
grep -c '^diff --git' patches/ps2recomp.patch
