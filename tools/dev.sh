#!/bin/bash
# src/ einbinden, bauen, starten: dev.sh <Sekunden>
cd "$(dirname "$0")/.."
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/recompile.ps1 -SkipTranslate > work/elf/pipeline.log 2>&1 || { tail -3 work/elf/pipeline.log; grep -E ' error|error:' work/elf/build.log | head; exit 1; }
grep -qaE 'ps2EntryRunner.exe$' work/elf/pipeline.log || { grep -E 'error' work/elf/build.log | head; exit 1; }
TD3_THREADS=1 bash tools/run.sh "${1:-25}"
