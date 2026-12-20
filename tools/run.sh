#!/bin/bash
# Startet die native Version aus work/elf für <Sekunden>; Ausgabe in work/elf/run.log.
cd "$(dirname "$0")/../work/elf" && mkdir -p ../save
timeout "${1:-30}" ../../tools/ext/PS2Recomp/out/ninja/ps2xRuntime/ps2EntryRunner.exe td3.elf > run.log 2>&1
echo "exit $?"
grep -avE '^INFO|devreorder|^[0-9:.]+\s+[0-9]+\s|Loading segment|^\s*$' run.log | cut -c1-260 > run.txt
