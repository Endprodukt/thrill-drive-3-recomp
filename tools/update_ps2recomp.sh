#!/bin/sh
# Bringt tools/ext/PS2Recomp auf den Stand von patches/ps2recomp.patch. Was dort anders war, bleibt als "git stash" erhalten
# (zurück mit: git -C tools/ext/PS2Recomp stash pop). out/ und der erzeugte Code sind davon nicht berührt.
set -e
cd "$(dirname "$0")/.."
patch=$PWD/patches/ps2recomp.patch p=tools/ext/PS2Recomp
if git -C $p apply --reverse --check --whitespace=nowarn "$patch" 2>/dev/null; then echo "PS2Recomp ist auf dem Stand des Patches"; exit 0; fi
git -C $p stash push --include-untracked -m "vor update_ps2recomp" || { echo "Sichern fehlgeschlagen, nichts geändert"; exit 1; }
git -C $p apply --whitespace=nowarn "$patch" || { echo "Der Patch passt nicht. Der alte Stand kommt zurück mit: git -C $p stash pop"; exit 1; }
echo "PS2Recomp ist jetzt auf dem Stand des Patches; der alte liegt in: git -C $p stash list"
