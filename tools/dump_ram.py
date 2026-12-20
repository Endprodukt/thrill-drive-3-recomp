"""Sichert EE-RAM (32 MB) und IOP-RAM (2 MB) aus dem laufenden PCSX2-Fork (nur lesend).

  python tools/dump_ram.py <pid> <zielordner>          sofort sichern
  python tools/dump_ram.py --watch <pid> <zielordner>  direkt nach dem Emulatorstart aufrufen: sichert
      Hauptprogramm und Overlay im Ladezustand sowie alle entschlüsselten IRX-Module
"""
import ctypes
import ctypes.wintypes as wt
import os
import struct
import sys
import time

from extract_irx import irx_at

EE_SIZE, IOP_SIZE, APP_BASE = 32 << 20, 2 << 20, 0x300000
k32 = ctypes.WinDLL('kernel32', use_last_error=True)


k32.OpenProcess.restype = wt.HANDLE
k32.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_ulonglong, ctypes.c_void_p, ctypes.c_size_t,
                                  ctypes.POINTER(ctypes.c_size_t)]
psapi = ctypes.WinDLL('psapi')
psapi.EnumProcessModulesEx.argtypes = [wt.HANDLE, ctypes.c_void_p, wt.DWORD, ctypes.POINTER(wt.DWORD), wt.DWORD]


def read(h, addr, n):
    buf, got = ctypes.create_string_buffer(n), ctypes.c_size_t()
    k32.ReadProcessMemory(h, addr, buf, n, ctypes.byref(got))
    return buf.raw if got.value == n else None


def find_memory(h):
    """Der Emulator exportiert Zeiger auf seinen Speicher: EEmem und IOPmem (0, solange keine VM läuft)."""
    mods, need = (ctypes.c_ulonglong * 1)(), wt.DWORD()
    if not psapi.EnumProcessModulesEx(h, mods, ctypes.sizeof(mods), ctypes.byref(need), 3):
        return 0, 0
    base = mods[0]
    u32 = lambda rva, n=1: struct.unpack('<%dI' % n, read(h, base + rva, 4 * n))
    table, = u32(u32(0x3c)[0] + 24 + 112)
    count, funcs, names, ords = u32(table + 24, 4)
    found = {}
    for i in range(count):
        name = read(h, base + u32(names + 4 * i)[0], 16).split(b'\0')[0]
        if name in (b'EEmem', b'IOPmem'):
            index, = struct.unpack('<H', read(h, base + ords + 2 * i, 2))
            found[name], = struct.unpack('<Q', read(h, base + u32(funcs + 4 * index)[0], 8))
    return found.get(b'EEmem', 0), found.get(b'IOPmem', 0)


def save(out, name, data):
    with open(os.path.join(out, name), 'wb') as f:
        f.write(data)


def dump(h, out):
    ee, iop = find_memory(h)
    data = read(h, ee, EE_SIZE) if ee else None
    if not data or data[APP_BASE:APP_BASE + 4] != b'MWo3':
        raise SystemExit('EE-RAM mit MWo3-Header bei 0x300000 nicht gefunden')
    save(out, 'ee.bin', data)
    print('MWo3:', ['%#x' % v for v in struct.unpack('<7I', data[APP_BASE + 4:APP_BASE + 32])])
    save(out, 'iop.bin', read(h, iop, IOP_SIZE))


def watch(h, out, seconds=170):
    t0, ee, iop = time.time(), 0, 0
    while not (ee and iop) and time.time() - t0 < 60:
        ee, iop = find_memory(h)
        time.sleep(0.05)
    if not (ee and iop):
        raise SystemExit('RAM nicht gefunden (EE %s, IOP %s)' % (ee, iop))
    todo, seen = {'resident', 'overlay'}, set()
    while todo and time.time() - t0 < seconds:
        # Startcode des Hauptprogramms: li v1,0x3c; syscall bei 0x100234; BSS-Ende passt zu unserer Version
        if 'resident' in todo and read(h, ee + 0x100234, 8) == b'\x3c\0\x03\x24\x0c\0\0\0' \
                and read(h, ee + 0x100198, 4) == b'\xf0\x0f\x63\x24' and any(read(h, ee + 0x1a6960, 4)):
            save(out, 'resident.bin', read(h, ee, EE_SIZE))
            todo.remove('resident')
            print('Hauptprogramm nach %.1f s' % (time.time() - t0), flush=True)
        if 'overlay' in todo and read(h, ee + APP_BASE, 4) == b'MWo3' and any(read(h, ee + 0x49ebb0, 24)):
            save(out, 'overlay.bin', read(h, ee, EE_SIZE))
            todo.remove('overlay')
            print('Overlay nach %.1f s' % (time.time() - t0), flush=True)
        d = read(h, iop, IOP_SIZE)
        pos = d.find(b'\x7fELF')
        while pos >= 0:
            if d[pos + 16:pos + 18] == b'\x80\xff':
                r = irx_at(d, pos)
                if r and (r[0], len(r[2])) not in seen:
                    seen.add((r[0], len(r[2])))
                    save(out, r[0].lower().replace('/', '_') + '.irx', r[2])
                    print('%s %#x, %d Bytes' % (r[0], r[1], len(r[2])), flush=True)
            pos = d.find(b'\x7fELF', pos + 1)
    print('offen:', todo or 'nichts')


if __name__ == '__main__':
    args = sys.argv[1:]
    watching = args[:1] == ['--watch']
    args = args[watching:]
    if len(args) != 2:
        raise SystemExit(__doc__)
    handle = k32.OpenProcess(0x0410, False, int(args[0]))
    if not handle:
        raise SystemExit('Prozess %s nicht lesbar (Fehler %d)' % (args[0], ctypes.get_last_error()))
    os.makedirs(args[1], exist_ok=True)
    (watch if watching else dump)(handle, args[1])
