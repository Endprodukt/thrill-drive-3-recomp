"""Baut aus den eigenen RAM-Abzügen eine ELF samt Funktionsliste (CSV) und TOML für PS2Recomp.

  python tools/make_elf.py <laufend/ee.bin> <overlay.bin> <zielordner>

Code kommt aus dem laufenden Spiel (Importe verknüpft, geschützte Blöcke entschlüsselt),
Daten aus dem Abzug direkt nach dem Laden des Overlays (vor dem ersten Schreibzugriff des Spiels).
"""
import bisect
import os
import struct
import sys

# Eigener Startcode: überspringt Konamis Netzwerk-/Update-Boot und beginnt dort, wo `overlay_init`
# das Spiel startet (GP des Overlays, Konstruktoren, Modulstart).
ENTRY = 0x2ff000
APP_GP, APP_START, APP_CTORS = 0x4a70f0, 0x37acd0, (0x49ebb0, 0x49ebc8)
STACK_TOP = 0x2e53f0
# (Name, Start, Ende, Quelle, ausführbar); Quellen: 0 laufend, 1 Ladezustand des Overlays, 2 Startcode
LAYOUT = [
    ('.text', 0x100000, 0x197000, 0, True),
    ('.data', 0x197000, 0x2f0000, 1, False),       # Bibliotheken des Hauptprogramms, bereits initialisiert
    ('.boot', ENTRY, ENTRY + 0x100, 2, True),
    ('.app.text', 0x300000, 0x421100, 0, True),
    ('.app.vu', 0x421100, 0x435f00, 1, False),     # VU-Mikrocode und Pakete, liegt im Original in .text
    ('.app.data', 0x435f00, 0x49e800, 1, False),
    ('.app.init', 0x49e800, 0x49ebb0, 1, True),    # Konstruktoren
    ('.app.ctors', 0x49ebb0, 0x49ff80, 1, False),
    ('.app.bss', 0x49ff80, 0x1fb4c80, None, False),
]
JR_RA = 0x03e00008


def boot_code(overlay):
    """Startcode als MIPS-Befehle an ENTRY."""
    def li(r, v):
        return [0x3c000000 | r << 16 | v >> 16, 0x34000000 | r << 21 | r << 16 | v & 0xffff]

    def jal(t):
        return [0x0c000000 | t >> 2, 0]
    code = li(29, STACK_TOP - 0x40) + li(28, APP_GP)
    code += [0x24040001, 0x2405001e, 0x24030029, 0x0000000c]    # ChangeThreadPriority(1, 30) wie das Hauptprogramm
    for a in range(*APP_CTORS, 4):
        code += jal(struct.unpack_from('<I', overlay, a)[0])
    code += [0x24040000, 0x24050000] + jal(APP_START)
    loop = len(code)
    code += [0x24030032, 0x0000000c]                # SleepThread, danach zurück
    code += [0x08000000 | (ENTRY + loop * 4) >> 2, 0]
    return struct.pack('<%dI' % len(code), *code).ljust(0x100, b'\0')


class Code:
    def __init__(self, mem, ranges):
        self.mem, self.ranges = mem, ranges

    def w(self, a):
        return struct.unpack_from('<I', self.mem, a)[0]

    def inside(self, a):
        return not a & 3 and any(s <= a < e for s, e in self.ranges)


def branch_target(w, a):
    op, rt = w >> 26, w >> 16 & 31
    if op in (4, 5, 6, 7, 20, 21, 22, 23) or (op == 1 and rt in (0, 1, 2, 3, 16, 17, 18, 19)) \
            or (op in (16, 17, 18) and w >> 21 & 31 == 8):
        d = w & 0xffff
        return a + 4 + ((d - 0x10000 if d & 0x8000 else d) << 2)
    return None


def jump_table(c, a):
    """Ziele eines `jr reg` über eine Sprungtabelle: lui/addiu (oder lw-Offset) davor auswerten."""
    hi, bases = {}, set()
    for p in range(max(a - 64, 0), a, 4):
        w = c.w(p)
        op, rs, rt = w >> 26, w >> 21 & 31, w >> 16 & 31
        imm = w & 0xffff
        low = imm - 0x10000 if imm & 0x8000 else imm
        if op == 15:
            hi[rt] = imm << 16
        elif op in (9, 35) and rs in hi:
            bases.add((hi[rs] + low) & 0xffffffff)
        elif op == 0 and w & 63 in (0x21, 0x2d):   # addu: Basis kann im Zielregister weiterleben
            for r in (rs, rt):
                if r in hi:
                    hi[w >> 11 & 31] = hi[r]
    best = []
    for b in bases:
        t = []
        while b + 4 * len(t) + 4 <= len(c.mem) and len(t) < 1024:
            v = c.w(b + 4 * len(t))
            if not c.inside(v) or abs(v - a) > 0x10000:
                break
            t.append(v)
        if len(t) > len(best):
            best = t
    return best


def pointers(c, data):
    """Adressen im Code, auf die Daten oder lui/addiu-Paare zeigen."""
    out = set()
    for s, e in data:
        for a in range(s, e, 4):
            if c.inside(c.w(a)):
                out.add(c.w(a))
    for s, e in c.ranges:
        hi = {}
        for a in range(s, e, 4):
            w = c.w(a)
            op, rs, rt, imm = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 0xffff
            if op == 15:
                hi[rt] = (imm << 16, a)
            elif op == 9 and rs in hi and a - hi[rs][1] <= 64:
                v = hi[rs][0] + (imm - 0x10000 if imm & 0x8000 else imm)
                if c.inside(v):
                    out.add(v)
    return out


def scan(c, start, limit):
    """Ende einer Funktion: erster Rücksprung hinter dem weitesten Vorwärtsziel."""
    far, a, targets = start, start, set()
    while a < limit:
        w = c.w(a)
        t = branch_target(w, a)
        if t is not None and start <= t < limit:
            far = max(far, t)
        end = False
        if w >> 26 == 2:
            t = (w & 0x3ffffff) << 2
            if start <= t < limit and t - a < 0x4000:
                far = max(far, t)
            end = True
        elif w == JR_RA:
            end = True
        elif w & 0xfc1fffff == 8:
            table = jump_table(c, a)
            targets.update(table)
            far = max([far] + [t for t in table if start <= t < limit])
            end = True
        elif w >> 16 == 0x1000 and w & 0x8000:     # b rückwärts
            end = True
        a += 8 if end else 4
        if end and far < a:
            return a, targets
    return limit, targets


def functions(c, data):
    calls = {(c.w(a) & 0x3ffffff) << 2 for s, e in c.ranges for a in range(s, e, 4) if c.w(a) >> 26 == 3}
    starts = {t for t in calls if c.inside(t)} | {ENTRY}
    ptrs = pointers(c, data)
    result, tables = {}, set()
    while True:
        order = sorted(starts)
        result, gaps = {}, set()
        for s, e in c.ranges:
            local = order[bisect.bisect_left(order, s):bisect.bisect_left(order, e)]
            for i, f in enumerate(local):
                limit = local[i + 1] if i + 1 < len(local) else e
                end, t = scan(c, f, limit)
                tables |= t
                result[f] = end
                while end < limit and c.w(end) == 0:
                    end += 4
                # Nur echte Codezeiger oder ein Prolog eröffnen in der Lücke eine neue Funktion
                if end < limit:
                    near = [p for p in ptrs if end <= p < limit]
                    if c.w(end) >> 16 == 0x27bd or end in ptrs or end % 8 == 0:
                        gaps.add(end)
                    elif near:
                        gaps.add(min(near))
        if gaps <= starts:
            break
        starts |= gaps
    entries = sorted(p for p in ptrs - tables if p not in result)
    return result, entries


def write_elf(path, mems):
    names = b'\0' + b'\0'.join(n.encode() for n, *_ in LAYOUT) + b'\0.shstrtab\0'
    ehdr, phsz, shsz = 52, 32, 40
    off = (ehdr + phsz * len(LAYOUT) + 0xfff) & ~0xfff
    blobs, ph, sh = [], b'', b'\0' * shsz
    for name, s, e, src, ex in LAYOUT:
        blob = mems[src][s:e] if src is not None else b''
        ph += struct.pack('<8I', 1, off, s, s, len(blob), e - s, 5 if ex else 6, 0x1000)
        sh += struct.pack('<10I', names.index(name.encode() + b'\0'), 8 if src is None else 1,
                          6 if ex else 3, s, off, e - s, 0, 0, 16, 0)
        blobs.append((off, blob))
        off = (off + len(blob) + 0xfff) & ~0xfff
    sh += struct.pack('<10I', names.index(b'.shstrtab'), 3, 0, 0, off, len(names), 0, 0, 1, 0)
    shoff = (off + len(names) + 15) & ~15
    head = b'\x7fELF\x01\x01\x01' + b'\0' * 9 + struct.pack(
        '<HHIIIIIHHHHHH', 2, 8, 1, ENTRY, ehdr, shoff, 0x20924001, ehdr, phsz, len(LAYOUT),
        shsz, len(LAYOUT) + 2, len(LAYOUT) + 1)
    out = bytearray(shoff)
    out[:len(head + ph)] = head + ph
    for o, b in blobs + [(off, names)]:
        out[o:o + len(b)] = b
    with open(path, 'wb') as f:
        f.write(out + sh)


def main(running, overlay, out):
    mems = [open(p, 'rb').read() for p in (running, overlay)]
    mems.append(b'\0' * ENTRY + boot_code(mems[1]))
    mem = bytearray(32 << 20)
    for _, s, e, src, _ in LAYOUT:
        if src is not None:
            mem[s:e] = mems[src][s:e]
    code = [(s, e) for _, s, e, _, ex in LAYOUT if ex]
    data = [(s, e) for _, s, e, src, ex in LAYOUT if not ex and src is not None]
    c = Code(mem, code)
    funcs, entries = functions(c, data)
    os.makedirs(out, exist_ok=True)
    elf, csv = os.path.join(out, 'td3.elf'), os.path.join(out, 'td3_functions.csv')
    write_elf(elf, mems)
    with open(csv, 'w', newline='\n') as f:
        f.write('Name,Start,End,Size\n')
        for s, e in sorted(funcs.items()):
            f.write('%s_%08x,0x%08x,0x%08x,%d\n' % ('entry' if s == ENTRY else 'sub', s, s, e, e - s))
    p = lambda x: os.path.abspath(x).replace('\\', '/')
    with open(os.path.join(out, 'td3.toml'), 'w', encoding='utf8', newline='\n') as f:
        f.write('[general]\ninput = "%s"\noutput = "%s"\nghidra_output = "%s"\n'
                'single_file_output = false\npatch_syscalls = false\npatch_cop0 = true\n'
                'patch_cache = true\nstubs = []\nskip = []\n' % (p(elf), p(os.path.join(out, 'cpp')), p(csv)))
    covered = sum(e - s for s, e in funcs.items())
    total = sum(1 for s, e in code for a in range(s, e, 4) if c.w(a)) * 4
    print('%d Funktionen, %d Bytes (%d Bytes Code ungleich null), %d Zeiger mitten in Funktionen'
          % (len(funcs), covered, total, len(entries)))


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
