"""Sucht vollständige IRX-Module in RAM-Abzügen und speichert sie.

  python tools/extract_irx.py <zielordner> <abzug.bin> [...]
"""
import os
import re
import struct
import sys


def irx_at(d, a):
    """Liefert (Name, Version, Bytes) oder None, wenn Sektions- oder Relokationsdaten beschädigt sind."""
    h = struct.unpack('<HHIIIIIHHHHHH', d[a + 16:a + 52])
    shoff, shnum, shstr = h[5], h[11], h[12]
    if h[0] != 0xff80 or h[10] != 40 or not 0 < shnum < 64 or a + shoff + 40 * shnum > len(d):
        return None
    sh = [struct.unpack('<10I', d[a + shoff + i * 40:a + shoff + i * 40 + 40]) for i in range(shnum)]
    if sh[0][1] or shstr >= shnum or sh[shstr][1] != 3 or any(s[1] != 8 and s[4] + s[5] > 0x200000 for s in sh):
        return None
    end = max([shoff + 40 * shnum] + [s[4] + s[5] for s in sh if s[1] != 8])
    b = d[a:a + end]
    info = [b[s[4]:s[4] + s[5]] for s in sh if s[1] == 0x70000080]
    if not info or len(b) != end:
        return None
    for s in sh:
        if s[1] == 9:   # REL: jede Typangabe muss ein bekannter MIPS-Typ sein
            if any(b[s[4] + i + 4] not in (2, 4, 5, 6) for i in range(0, s[5], 8)):
                return None
    return info[0][26:].split(b'\0')[0].decode('latin1'), struct.unpack('<H', info[0][24:26])[0], b


def main(out, paths):
    os.makedirs(out, exist_ok=True)
    for p in paths:
        with open(p, 'rb') as f:
            d = f.read()
        for m in re.finditer(rb'\x7fELF', d):
            r = irx_at(d, m.start())
            if not r:
                print('%s %#x: unvollständig' % (p, m.start()))
                continue
            name, ver, b = r
            with open(os.path.join(out, name.lower() + '.irx'), 'wb') as f:
                f.write(b)
            print('%s %#x: %s %#x, %d Bytes' % (p, m.start(), name, ver, len(b)))


if __name__ == '__main__':
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2:])
