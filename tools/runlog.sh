#!/bin/bash
# Verdichtetes Protokoll des letzten Laufs: SJIS nach UTF-8, Wiederholungen gezählt
cd "$(dirname "$0")/../work/elf"
iconv -f CP932 -t UTF-8 -c run.txt | grep -av "${1:-^  #}" | awk '!n[$0]++' | cut -c1-${2:-200}
