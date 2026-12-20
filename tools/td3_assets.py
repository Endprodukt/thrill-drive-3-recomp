"""Entpackt die unverschlüsselten Spieldaten von Thrill Drive 3 aus dem eigenen HDD-Image.

  python tools/td3_assets.py extract  <hdd.img> <ziel>     PFS-Partition D44-JA -> Dateien
  python tools/td3_assets.py textures <ziel> <png-ordner>  AFS -> BD1 -> TIM2/TEX -> PNG
"""
import collections
import os
import struct
import sys

GAME_PARTITION = b'D44-JA'
SECTOR = 512


def find_partition(f, wanted):
    """Läuft die APA-Partitionsliste ab und liefert den Startsektor."""
    pos, seen = 0, set()
    while pos not in seen:
        seen.add(pos)
        f.seek(pos * SECTOR)
        h = f.read(1024)
        if h[4:8] != b'APA\0':
            break
        if wanted in h[16:48]:
            return struct.unpack('<I', h[64:68])[0]
        pos, = struct.unpack('<I', h[8:12])
    raise SystemExit('Partition %r nicht gefunden' % wanted)


class Pfs:
    """Nur lesender PFS-Zugriff (Hauptpartition ohne Unterpartitionen)."""

    def __init__(self, f, start):
        self.f, self.base = f, start * SECTOR
        sb = self._read(0x400000, 64)
        if sb[:4] != b'\0SFP':
            raise SystemExit('kein PFS-Superblock')
        self.zone, = struct.unpack('<I', sb[16:20])
        self.root, = struct.unpack('<I', sb[32:36])

    def _read(self, off, n):
        self.f.seek(self.base + off)
        return self.f.read(n)

    def data(self, zone):
        node = self._read(zone * self.zone, 1024)
        if node[4:8] != b'DGES':
            raise ValueError('ungültige Inode in Zone %d' % zone)
        size, = struct.unpack('<Q', node[0x3d8:0x3e0])
        out = bytearray()
        for i in range(1, 114):
            if len(out) >= size:
                break
            number, _, count = struct.unpack('<IHH', node[40 + i * 8:48 + i * 8])
            if count == 0:
                break
            out += self._read(number * self.zone, count * self.zone)
        if len(out) < size:
            raise ValueError('Datei in Zone %d braucht weitere Segmente' % zone)
        return bytes(out[:size])

    def walk(self, zone=None, path=''):
        d, o = self.data(self.root if zone is None else zone), 0
        while o + 8 <= len(d):
            inode, _, nlen, alloc = struct.unpack('<IBBH', d[o:o + 8])
            step = alloc & 0xfff
            if step == 0:
                break
            name = d[o + 8:o + 8 + nlen].decode('latin1')
            if inode and name not in ('', '.', '..'):
                if alloc & 0xf000 == 0x1000:
                    yield from self.walk(inode, path + name + '/')
                else:
                    yield path + name, inode
            o += step


def safe_join(root, rel):
    p = os.path.abspath(os.path.join(root, *[s.replace(':', '_') for s in rel.split('/')]))
    if not p.startswith(os.path.abspath(root) + os.sep):
        raise ValueError('unsicherer Pfad: ' + rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    return p


def afs(d):
    n, = struct.unpack('<I', d[4:8])
    names, _ = struct.unpack('<II', d[8 + 8 * n:16 + 8 * n])
    for i in range(n):
        o, l = struct.unpack('<II', d[8 + 8 * i:16 + 8 * i])
        yield d[names + 48 * i:names + 48 * i + 32].split(b'\0')[0].decode('latin1'), d[o:o + l]


def bd1(d):
    """BD1: Anzahl bei 0x10, danach Paare (Offset, Größe | Flags << 24)."""
    n, = struct.unpack('<I', d[16:20])
    for i in range(n):
        o, s = struct.unpack('<II', d[20 + 8 * i:28 + 8 * i])
        s &= 0xffffff
        if s and o + s <= len(d):
            yield i, d[o:o + s]


def leaves(d, path=''):
    for i, part in bd1(d):
        p = '%s_%02d' % (path, i)
        if part[:4] == b'BD1\x02':
            yield from leaves(part, p)
        else:
            yield p, part


def palette(raw, csm1, size=4):
    cols = [tuple(raw[i:i + 3]) + (min(255, raw[i + 3] * 2) if size == 4 else 255,)
            for i in range(0, len(raw), size)]
    if csm1 and len(cols) == 256:   # CSM1: Blöcke 8-15 und 16-23 sind vertauscht
        cols = [cols[(i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1] for i in range(256)]
    return cols


def indexed(pix, cols, w, h, bpp):
    if bpp == 4:
        pix = bytes(v for b in pix[:w * h // 2] for v in (b & 15, b >> 4))
    return b''.join(bytes(cols[v]) for v in pix[:w * h])


def transfer(d, o):
    """GS-Upload-Paket: GIF-Tag, vier A+D-Register, IMAGE-Tag."""
    regs = {d[o + 24 + 16 * i]: struct.unpack('<Q', d[o + 16 + 16 * i:o + 24 + 16 * i])[0] for i in range(4)}
    r = regs[0x52]
    return r & 0xfff, r >> 32 & 0xfff, regs[0x50] >> 56 & 0x3f


def tex(d):
    psm, _, clut, _, _, qwc, image = struct.unpack('<7I', d[16:44])
    bpp = {0x13: 8, 0x14: 4}[psm]
    w, h, dpsm = transfer(d, image)
    if dpsm != psm:
        raise ValueError('umgerechneter Upload (DPSM %#x)' % dpsm)
    cols = palette(d[clut + 0x60:clut + 0x60 + (1024 if bpp == 8 else 64)], True)
    return w, h, indexed(d[image + 0x60:image + 0x60 + qwc * 16], cols, w, h, bpp)


def tim2(d):
    _, clut_size, img_size, head, _, _, _, clut_type, img_type, w, h = struct.unpack('<IIIHHBBBBHH', d[16:40])
    body = d[16 + head:]
    if img_type == 3:
        return w, h, b''.join(body[i:i + 3] + bytes([min(255, body[i + 3] * 2)]) for i in range(0, w * h * 4, 4))
    if img_type == 2:
        return w, h, b''.join(body[i:i + 3] + b'\xff' for i in range(0, w * h * 3, 3))
    size = {2: 3, 3: 4}[clut_type & 0x3f]   # RGB24 oder RGBA32
    bpp = {4: 4, 5: 8}[img_type]
    cols = palette(body[img_size:img_size + (size << bpp)], not clut_type & 0x80, size)
    return w, h, indexed(body, cols, w, h, bpp)


def cmd_extract(img, out):
    with open(img, 'rb') as f:
        pfs = Pfs(f, find_partition(f, GAME_PARTITION))
        for name, inode in pfs.walk():
            d = pfs.data(inode)
            with open(safe_join(out, name), 'wb') as o:
                o.write(d)
            print('%10d %s' % (len(d), name))


def cmd_textures(src, out):
    from PIL import Image
    kinds, errors = collections.Counter(), collections.Counter()
    for root, _, files in os.walk(src):
        for fn in sorted(files):
            if not fn.endswith('.afs'):
                continue
            with open(os.path.join(root, fn), 'rb') as f:
                entries = list(afs(f.read()))
            for name, blob in entries:
                if blob[:4] != b'BD1\x02':
                    continue
                for path, part in leaves(blob):
                    magic = part[:4]
                    kinds[magic] += 1
                    decode = {b'TEX\xa5': tex, b'TIM2': tim2}.get(magic)
                    if not decode:
                        continue
                    try:
                        w, h, rgba = decode(part)
                        Image.frombytes('RGBA', (w, h), rgba).save(
                            safe_join(out, '%s/%s%s.png' % (fn[:-4], os.path.splitext(name)[0], path)))
                        kinds['PNG'] += 1
                    except Exception as e:
                        errors['%r: %s' % (magic, e)] += 1
    print('Blocktypen:', kinds.most_common(20))
    print('Fehler:', errors.most_common(10))


if __name__ == '__main__':
    cmds = {'extract': cmd_extract, 'textures': cmd_textures}
    if len(sys.argv) != 4 or sys.argv[1] not in cmds:
        raise SystemExit(__doc__)
    cmds[sys.argv[1]](*sys.argv[2:])
