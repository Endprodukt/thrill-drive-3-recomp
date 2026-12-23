"""Übersetzt die IOP-Module des Spiels (Ton- und Dateitreiber, MIPS R3000A) vorab nach C++.

  python tools/iop_recomp.py <Ziel.cpp> <Modul.irx>@<Ladeadresse> ...

Jedes Modul wird wie vom Lader (ps2xIOP, iop_module_loader.cpp) an seine Adresse gelegt und in Blöcke zerlegt: gerade
Befehlsfolgen bis zum nächsten Sprung samt dessen Folgebefehl. Jeder Block wird eine C++-Funktion, die genau das tut, was
der Interpreter (iop_cpu.cpp) für diese Befehle täte: gleiche Register, gleiche Speicherzugriffe in gleicher Reihenfolge,
gleiche Zahl von Takten, auch die verzögerte Wirkung von Ladebefehlen. Was ein Block nicht selbst darf, gibt er vor dem
Befehl an den Interpreter ab: Zugriffe außerhalb des RAM (Hardware), Ausnahmen, Systemaufrufe, Importe.

Die Runtime benutzt die Blöcke nur, solange der Code im Speicher dieselbe Prüfsumme hat wie hier; sonst läuft alles wie
bisher im Interpreter. Das Ergebnis ist aus dem Spiel erzeugter Code und gehört nicht in ein öffentliches Repo.
"""
import struct
import sys

RAM = 0x200000
MAX_BLOCK = 48


def load_module(path, base):
    """Das Modul so im Speicher, wie es der Lader ablegt: (Abbild ab base, ausführbare Bereiche, Sprungziele aus Zeigern)."""
    data = open(path, 'rb').read()
    if data[:4] != b'\x7fELF':
        raise SystemExit(f'{path}: keine ELF-Datei')
    etype, = struct.unpack_from('<H', data, 16)
    entry, phoff, shoff = struct.unpack_from('<III', data, 24)
    phentsize, phnum, shentsize, shnum = struct.unpack_from('<HHHH', data, 42)
    if etype not in (0xFF80, 0xFF81):
        raise SystemExit(f'{path}: kein verschiebbares IOP-Modul')
    loads = []
    for i in range(phnum):
        ptype, offset, vaddr, _, filesz, memsz = struct.unpack_from('<IIIIII', data, phoff + i * phentsize)
        if ptype == 1 and memsz:
            loads.append((offset, vaddr, filesz, memsz))
    if not loads:
        raise SystemExit(f'{path}: kein ladbares Segment')
    low = min(l[1] for l in loads)
    high = max(l[1] + l[3] for l in loads)
    image = bytearray(high - low)
    for offset, vaddr, filesz, _ in loads:
        image[vaddr - low:vaddr - low + filesz] = data[offset:offset + filesz]
    sections = [struct.unpack_from('<IIIIIIIIII', data, shoff + i * shentsize) for i in range(shnum)]

    def word(at):
        return struct.unpack_from('<I', image, at)[0]

    def put(at, value):
        struct.pack_into('<I', image, at, value & 0xFFFFFFFF)

    pointers = []
    for _, stype, _, _, offset, size, _, _, _, entsize in sections:
        if stype != 9:  # SHT_REL
            continue
        hi16 = []
        for at in range(offset, offset + size - 7, max(entsize, 8)):
            place, info = struct.unpack_from('<II', data, at)
            kind = info & 0xFF
            if info >> 8:
                raise SystemExit(f'{path}: Verschiebung mit Symbol, nicht unterstützt')
            if place + 4 > len(image):
                continue
            w = word(place)
            if kind == 2 or kind == 3:
                put(place, w + base)
                pointers.append(w + base & 0xFFFFFFFF)
            elif kind == 4:
                put(place, (w & 0xFC000000) | ((((w & 0x03FFFFFF) << 2) + base) >> 2 & 0x03FFFFFF))
            elif kind == 5:
                hi16.append(place)
            elif kind == 6:
                lo = (w & 0xFFFF) - 0x10000 if w & 0x8000 else w & 0xFFFF
                for h in hi16:
                    hw = word(h)
                    hi = ((hw & 0xFFFF) - 0x10000 if hw & 0x8000 else hw & 0xFFFF) << 16
                    put(h, (hw & 0xFFFF0000) | ((hi + lo + base + 0x8000) >> 16 & 0xFFFF))
                hi16 = []
                put(place, (w & 0xFFFF0000) | (lo + base & 0xFFFF))
            elif kind == 1:
                put(place, (w & 0xFFFF0000) | (w + base & 0xFFFF))
            elif kind != 0:
                raise SystemExit(f'{path}: Verschiebung der Art {kind}, nicht unterstützt')
    code = []
    for _, stype, flags, addr, _, size, _, _, _, _ in sections:
        if stype == 1 and flags & 4 and size >= 8:
            code.append((base + addr - low, base + addr - low + (size & ~3)))
    return image, code, pointers + [base + entry - low]


def fnv(image, base, begin, end):
    h = 0x811C9DC5
    for at in range(begin - base, end - base, 4):
        h = ((h ^ struct.unpack_from('<I', image, at)[0]) * 0x01000193) & 0xFFFFFFFF
    return h


class Ins:
    """Ein Befehl: kind 'op' (rechnen), 'load', 'store', 'branch' oder None (bleibt beim Interpreter)."""

    def __init__(self, pc, w, nxt):
        self.pc, self.w = pc, w
        self.kind = None
        self.reads = set()
        self.wreg = 0      # von einem Rechenbefehl geschriebenes Register (wie writtenReg im Interpreter)
        self.lreg = 0      # Ziel eines Ladebefehls
        self.merge = False  # lwl/lwr: setzt auf einem noch nicht angekommenen Ladewert auf
        self.body = None   # C++-Text; {OLD} steht bei lwl/lwr für den alten Registerwert
        self.cond = self.target = None
        self.static_target = None
        op, rs, rt, rd, sa, fn = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, w & 63
        imm = w & 0xFFFF
        simm = imm - 0x10000 if imm & 0x8000 else imm
        S, T = f'r[{rs}]', f'r[{rt}]'
        si = f'(int32_t){S}'
        ti = f'(int32_t){T}'
        addr = f'{S} + {simm & 0xFFFFFFFF:#x}u'

        def write(reg, value):
            self.kind = 'op'
            if reg:
                self.wreg = reg
                self.body = f'r[{reg}] = {value};'
            else:
                self.body = ''

        def bail_overflow(reg, expr):
            self.kind = 'op'
            self.wreg = reg
            store = f' r[{reg}] = (uint32_t)(int32_t)x;' if reg else ''
            self.body = f'const int64_t x = {expr}; if (x > 0x7FFFFFFFll || x < -0x80000000ll) {{BAIL}}{store}'

        def branch(cond, link=0):
            self.kind = 'branch'
            self.cond = cond
            self.static_target = (pc + 4 + (simm << 2)) & 0xFFFFFFFF
            self.target = f'{self.static_target:#x}u'
            if link:
                self.wreg = link
                self.body = f'r[{link}] = {pc + 8:#x}u;'

        if op == 0:
            if fn == 0x00:
                self.reads = {rt}; write(rd, f'{T} << {sa}')
            elif fn == 0x02:
                self.reads = {rt}; write(rd, f'{T} >> {sa}')
            elif fn == 0x03:
                self.reads = {rt}; write(rd, f'(uint32_t)({ti} >> {sa})')
            elif fn == 0x04:
                self.reads = {rs, rt}; write(rd, f'{T} << ({S} & 31u)')
            elif fn == 0x06:
                self.reads = {rs, rt}; write(rd, f'{T} >> ({S} & 31u)')
            elif fn == 0x07:
                self.reads = {rs, rt}; write(rd, f'(uint32_t)({ti} >> ({S} & 31u))')
            elif fn == 0x08:
                self.reads = {rs}; self.kind = 'branch'; self.cond = 'true'; self.target = S
            elif fn == 0x09:
                self.reads = {rs}; self.kind = 'branch'; self.cond = 'true'; self.target = S
                self.wreg = rd or 31
                self.body = f'r[{self.wreg}] = {pc + 8:#x}u;'
            elif fn == 0x10:
                write(rd, 'c.hi')
            elif fn == 0x11:
                self.reads = {rs}; self.kind = 'op'; self.body = f'c.hi = {S};'
            elif fn == 0x12:
                write(rd, 'c.lo')
            elif fn == 0x13:
                self.reads = {rs}; self.kind = 'op'; self.body = f'c.lo = {S};'
            elif fn == 0x18:
                self.reads = {rs, rt}; self.kind = 'op'
                self.body = f'const int64_t x = (int64_t){si} * (int64_t){ti}; c.lo = (uint32_t)x; c.hi = (uint32_t)((uint64_t)x >> 32);'
            elif fn == 0x19:
                self.reads = {rs, rt}; self.kind = 'op'
                self.body = f'const uint64_t x = (uint64_t){S} * {T}; c.lo = (uint32_t)x; c.hi = (uint32_t)(x >> 32);'
            elif fn == 0x1A:
                self.reads = {rs, rt}; self.kind = 'op'
                self.body = (f'const int32_t a = {si}, b = {ti}; '
                             'if (b == 0) { c.lo = a >= 0 ? 0xFFFFFFFFu : 1u; c.hi = (uint32_t)a; } '
                             'else if (a == (int32_t)0x80000000 && b == -1) { c.lo = (uint32_t)a; c.hi = 0u; } '
                             'else { c.lo = (uint32_t)(a / b); c.hi = (uint32_t)(a % b); }')
            elif fn == 0x1B:
                self.reads = {rs, rt}; self.kind = 'op'
                self.body = (f'const uint32_t a = {S}, b = {T}; '
                             'if (b == 0u) { c.lo = 0xFFFFFFFFu; c.hi = a; } else { c.lo = a / b; c.hi = a % b; }')
            elif fn == 0x20:
                self.reads = {rs, rt}; bail_overflow(rd, f'(int64_t){si} + {ti}')
            elif fn == 0x21:
                self.reads = {rs, rt}; write(rd, f'{S} + {T}')
            elif fn == 0x22:
                self.reads = {rs, rt}; bail_overflow(rd, f'(int64_t){si} - {ti}')
            elif fn == 0x23:
                self.reads = {rs, rt}; write(rd, f'{S} - {T}')
            elif fn == 0x24:
                self.reads = {rs, rt}; write(rd, f'{S} & {T}')
            elif fn == 0x25:
                self.reads = {rs, rt}; write(rd, f'{S} | {T}')
            elif fn == 0x26:
                self.reads = {rs, rt}; write(rd, f'{S} ^ {T}')
            elif fn == 0x27:
                self.reads = {rs, rt}; write(rd, f'~({S} | {T})')
            elif fn == 0x2A:
                self.reads = {rs, rt}; write(rd, f'{si} < {ti} ? 1u : 0u')
            elif fn == 0x2B:
                self.reads = {rs, rt}; write(rd, f'{S} < {T} ? 1u : 0u')
        elif op == 1:
            self.reads = {rs}
            if rt == 0x00:
                branch(f'{si} < 0')
            elif rt == 0x01:
                branch(f'{si} >= 0')
            elif rt == 0x10:
                branch(f'{si} < 0', 31)
            elif rt == 0x11:
                branch(f'{si} >= 0', 31)
        elif op == 2 or op == 3:
            self.kind = 'branch'
            self.cond = 'true'
            self.static_target = ((pc + 4) & 0xF0000000) | ((w & 0x03FFFFFF) << 2)
            self.target = f'{self.static_target:#x}u'
            if op == 3:
                self.wreg = 31
                self.body = f'r[31] = {pc + 8:#x}u;'
        elif op == 4:
            self.reads = {rs, rt}; branch(f'{S} == {T}')
        elif op == 5:
            self.reads = {rs, rt}; branch(f'{S} != {T}')
        elif op == 6:
            self.reads = {rs}; branch(f'{si} <= 0')
        elif op == 7:
            self.reads = {rs}; branch(f'{si} > 0')
        elif op == 8:
            self.reads = {rs}; bail_overflow(rt, f'(int64_t){si} + {simm}')
        elif op == 9:
            self.reads = {rs}; write(rt, addr)
        elif op == 0x0A:
            self.reads = {rs}; write(rt, f'{si} < {simm} ? 1u : 0u')
        elif op == 0x0B:
            self.reads = {rs}; write(rt, f'{S} < {simm & 0xFFFFFFFF:#x}u ? 1u : 0u')
        elif op == 0x0C:
            self.reads = {rs}; write(rt, f'{S} & {imm:#x}u')
        elif op == 0x0D:
            self.reads = {rs}; write(rt, f'{S} | {imm:#x}u')
        elif op == 0x0E:
            self.reads = {rs}; write(rt, f'{S} ^ {imm:#x}u')
        elif op == 0x0F:
            write(rt, f'{imm << 16:#x}u')
        elif op in (0x20, 0x21, 0x23, 0x24, 0x25):
            self.reads = {rs}; self.kind = 'load'; self.lreg = rt
            size, value = {0x20: (8, '(uint32_t)(int32_t)(int8_t)m.read8(a)'), 0x24: (8, 'm.read8(a)'),
                           0x21: (16, '(uint32_t)(int32_t)(int16_t)m.read16(a)'), 0x25: (16, 'm.read16(a)'),
                           0x23: (32, 'm.read32(a)')}[op]
            self.body = f'const uint32_t a = {addr}; if (!RAM{size}(a)) {{BAIL}}' + (f' {{LD}} = {value};' if rt else '')
        elif op in (0x22, 0x26):
            self.reads = {rs, rt}; self.kind = 'load'; self.lreg = rt; self.merge = True
            masks, shifts, way = (('0x00FFFFFFu, 0x0000FFFFu, 0x000000FFu, 0x00000000u', '24u, 16u, 8u, 0u', '<<') if op == 0x22 else
                                  ('0x00000000u, 0xFF000000u, 0xFFFF0000u, 0xFFFFFF00u', '0u, 8u, 16u, 24u', '>>'))
            self.body = (f'const uint32_t a = {addr}; if (!RAM32(a & ~3u)) {{BAIL}}'
                         + (f' static constexpr uint32_t mk[4] = {{{masks}}}, sh[4] = {{{shifts}}}; '
                            f'{{LD}} = ({{OLD}} & mk[a & 3u]) | (m.read32(a & ~3u) {way} sh[a & 3u]);' if rt else ''))
        elif op in (0x28, 0x29, 0x2B):
            self.reads = {rs, rt}; self.kind = 'store'
            size, cast = {0x28: (8, 'uint8_t'), 0x29: (16, 'uint16_t'), 0x2B: (32, 'uint32_t')}[op]
            self.body = f'const uint32_t a = {addr}; if (!RAM{size}(a)) {{BAIL}} m.write{size}(a, ({cast}){T});'
        elif op in (0x2A, 0x2E):
            self.reads = {rs, rt}; self.kind = 'store'
            if op == 0x2A:
                cases = [f'(o & 0xFFFFFF00u) | (v >> 24)', f'(o & 0xFFFF0000u) | (v >> 16)', f'(o & 0xFF000000u) | (v >> 8)', 'v']
            else:
                cases = ['v', f'(o & 0x000000FFu) | (v << 8)', f'(o & 0x0000FFFFu) | (v << 16)', f'(o & 0x00FFFFFFu) | (v << 24)']
            self.body = (f'const uint32_t a = {addr}; if (!RAM32(a & ~3u)) {{BAIL}} const uint32_t o = m.read32(a & ~3u), v = {T}; '
                         f'm.write32(a & ~3u, (a & 3u) == 0u ? {cases[0]} : (a & 3u) == 1u ? {cases[1]} : (a & 3u) == 2u ? {cases[2]} : {cases[3]});')
        # Importe: 'jr ra' mit der Nummer im Folgebefehl; die verteilt die Runtime, bevor sie Blöcke ansieht
        if w == 0x03E00008 and nxt is not None and nxt & 0xFFFF0000 == 0x24000000:
            self.kind = None
        self.reads.discard(0)
        if self.merge and rt:
            self.reads.add(rt)


def translate(name, image, base, begin, end, pointers, out):
    def word(pc):
        return struct.unpack_from('<I', image, pc - base)[0]

    count = (end - begin) // 4
    ins = [Ins(begin + 4 * i, word(begin + 4 * i), word(begin + 4 * i + 4) if i + 1 < count else None) for i in range(count)]
    # Ein Sprung braucht einen übersetzbaren Folgebefehl, der selbst kein Sprung ist
    for i, x in enumerate(ins):
        if x.kind == 'branch' and (i + 1 >= count or ins[i + 1].kind in (None, 'branch')):
            x.kind = None
    leaders = {begin} | {p for p in pointers if begin <= p < end and not p & 3}
    for i, x in enumerate(ins):
        if x.kind == 'branch':
            leaders.add(x.pc + 8)
            if x.static_target is not None and begin <= x.static_target < end:
                leaders.add(x.static_target)
        elif x.kind is None:
            leaders.add(x.pc + 4)
    index = [0] * count
    blocks = []
    total = 0
    for i in range(count):
        if ins[i].pc not in leaders or ins[i].kind is None:
            continue
        # Der Block: Befehle i .. i+n-1
        run = []
        k = i
        while k < count:
            x = ins[k]
            if x.kind is None:
                break
            if x.kind == 'branch':
                run += [x, ins[k + 1]]
                break
            run.append(x)
            k += 1
            if k < count and ins[k].pc in leaders:
                break
            if len(run) >= MAX_BLOCK:
                if k < count:
                    leaders.add(ins[k].pc)
                break
        lines = []
        pend = None      # (Register, Variable) eines Ladebefehls, dessen Wert noch nicht im Register steht
        branch = None
        for n, x in enumerate(run):
            delay = branch is not None
            state = ''
            if pend:
                state += f' c.pendingLoad = true; c.pendingLoadReg = {pend[0]}u; c.pendingLoadValue = {pend[1]};'
            if delay:
                state += ' c.branchPending = br; c.branchTarget = tg;'
            bail = f'{{ c.pc = {x.pc:#x}u;{state} return {n}u; }}'
            body = x.body or ''
            body = body.replace('{BAIL}', bail).replace('{LD}', f'ld{n}')
            body = body.replace('{OLD}', pend[1] if pend and pend[0] == x.lreg else f'r[{x.lreg}]')
            if x.kind == 'branch':
                # erst das Rücksprungregister, dann Bedingung und Ziel: so liest sie auch der Interpreter
                body += f' br = {x.cond}; tg = {x.target};'
                branch = x
            text = f'    {{ {body} }}' if body.strip() else ''
            if pend and pend[0] != x.wreg:
                text += f'{"    " if not text else " "}r[{pend[0]}] = {pend[1]};'
            if text:
                lines.append(f'{text} // {x.pc:x}')
            pend = (x.lreg, f'ld{n}') if x.kind == 'load' and x.lreg else None
        last = run[-1]
        leave = ''
        if pend:
            leave += f' c.pendingLoad = true; c.pendingLoadReg = {pend[0]}u; c.pendingLoadValue = {pend[1]};'
        leave += ' c.pc = br ? tg : ' + f'{last.pc + 4:#x}u;' if branch else f' c.pc = {last.pc + 4:#x}u;'
        loads = ', '.join(f'ld{n}' for n, x in enumerate(run) if x.kind == 'load' and x.lreg)
        head = '    uint32_t *const r = c.gpr.data();'
        if loads:
            head += f' uint32_t {loads};'
        if branch:
            head += ' bool br; uint32_t tg;'
        label = f'b_{run[0].pc:x}'
        out.append(f'template <class M> uint32_t {label}(IopCpuState &c, M &m)\n{{\n{head}\n' + '\n'.join(lines) +
                   f'\n   {leave} return {len(run)}u;\n}}\n')
        first = run[0]
        reads = 0
        for reg in first.reads:
            reads |= 1 << reg
        blocks.append(f'    {{{label}<IopMemory>, {label}<IopShadowMemory>, {reads:#x}u, {first.wreg}, {len(run)}}},')
        index[i] = len(blocks)
        total += len(run)
    if len(blocks) > 0xFFFF:
        raise SystemExit(f'{name}: zu viele Blöcke')
    tag = f'{begin:x}'
    out.append(f'const IopBlock blocks_{tag}[] = {{\n' + '\n'.join(blocks) + '\n};\n')
    out.append(f'const uint16_t index_{tag}[] = {{' + ''.join(('\n    ' if i % 24 == 0 else ' ') + f'{v},' for i, v in enumerate(index)) + '\n};\n')
    done = sum(1 for x in ins if x.kind is not None)
    print(f'{name}: {begin:#x}-{end:#x}, {len(blocks)} Funktionen aus {done} von {count} Befehlen')
    return f'    {{"{name}", {begin:#x}u, {end:#x}u, {fnv(image, base, begin, end):#x}u, index_{tag}, blocks_{tag}}},'


def main(target, modules):
    out = ['// Von tools/iop_recomp.py aus den IOP-Modulen des Spiels erzeugt. Nicht veröffentlichen.\n'
           '#include "emulator/core/iop_blocks.h"\n\n'
           'namespace ps2x::iop::detail\n{\nnamespace\n{\n'
           f'inline bool RAM8(uint32_t a) {{ return (a & 0x1FFFFFFFu) < {RAM:#x}u; }}\n'
           f'inline bool RAM16(uint32_t a) {{ return !(a & 1u) && (a & 0x1FFFFFFFu) + 1u < {RAM:#x}u; }}\n'
           f'inline bool RAM32(uint32_t a) {{ return !(a & 3u) && (a & 0x1FFFFFFFu) + 3u < {RAM:#x}u; }}\n']
    table = []
    for spec in modules:
        path, _, at = spec.rpartition('@')
        base = int(at, 16)
        image, code, pointers = load_module(path, base)
        name = path.replace('\\', '/').rsplit('/', 1)[-1]
        for begin, end in code:
            table.append(translate(name, image, base, begin, end, pointers, out))
    out.append('const IopBlockModule modules[] = {\n' + '\n'.join(table) + '\n};\n}\n\n'
               'const IopBlockSet &iopTranslatedBlocks()\n{\n'
               f'    static const IopBlockSet set{{modules, {len(table)}u}};\n    return set;\n}}\n}}\n')
    with open(target, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out))
    return 0


if __name__ == '__main__':
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2:]))
