"""Nennt zu einer Absturzmeldung in run.log die Funktionen.
   python tools/crash_names.py <run.log> <Liste>
Liste: beim Bauen unter Windows ps2EntryRunner.map (neben der EXE), im Paket release/Thrill-Drive-3-Recomp-*.map.
Die Liste muss vom selben Bau sein wie das abgestürzte Programm."""
import bisect
import re
import sys


def read_map(path):
    names, build = [], None
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = re.match(r'\s*Timestamp is ([0-9a-f]+)', line, re.I)
            if m:
                build = m.group(1).lower().zfill(8)
            m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s', line, re.I)  # Windows: Adresse mit Basis
            if m:
                names.append((int(m.group(2), 16) - 0x140000000, m.group(1)))
                continue
            m = re.match(r'([0-9a-f]{16}) [tTwW] (.+)', line)  # Linux: nm -nC
            if m:
                names.append((int(m.group(1), 16), m.group(2).strip()))
    names.sort()
    return names, build


def main(log, listing):
    names, build = read_map(listing)
    starts = [n[0] for n in names]
    with open(log, encoding='utf-8', errors='replace') as f:
        for line in f:
            if '[crash]' not in line:
                continue
            line = line.rstrip()
            m = re.search(r'build ([0-9a-f]{8})', line)
            if m and build and m.group(1) != build:
                print('ACHTUNG: die Liste gehört zu Bau %s, das Log zu %s' % (build, m.group(1)))
            m = re.search(r'(?:ps2EntryRunner|Thrill Drive 3)(?:\.exe)?\+0x([0-9a-f]+)', line)
            if m:
                at = int(m.group(1), 16)
                i = bisect.bisect_right(starts, at) - 1
                if i >= 0:
                    line += '   %s+0x%x' % (names[i][1][:120], at - starts[i])
            print(line)


if __name__ == '__main__':
    main(*sys.argv[1:3])
