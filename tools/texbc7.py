"""Macht aus einem Texturpack (ZIP oder Ordner mit tex_<Hash>.png/.webp) ein BC7-Pack.

  python tools/texbc7.py <Pack.zip oder Ordner> <Ziel.zip> [--threads 12] [--uber 0]

Jedes Bild wird als tex_<Hash>.dds gespeichert: BC7 mit fertigen Verkleinerungsstufen, so wie die Grafikkarte es
direkt liest. Das Spiel muss dann nichts mehr entpacken, und die Bilder belegen ein Viertel des Grafikspeichers; dafür
ist das Pack größer als eines aus WebP. Alpha steht schon so im Bild, wie das Spiel rechnet (128 ist deckend, und genau das bleibt eine deckende Fläche).
Braucht Pillow und work/bc7pack.dll (siehe tools/bc7pack.cpp).
"""
import argparse
import ctypes
import io
import os
import re
import struct
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

from PIL import Image

NAME = re.compile(r'^tex_[0-9a-f]{16}\.(png|webp)$', re.I)
LEVELS = 5  # wie kTextureLevels im Renderer: kleinere Stufen würden Nachbarbilder einer geteilten Textur mischen
HALF = bytes(128 if a == 255 else (a + 1) // 2 for a in range(256))
HERE = os.path.dirname(os.path.abspath(__file__))


def sources(path):
    """Liefert (Name, Funktion, die die Datei liest)."""
    if os.path.isdir(path):
        for folder, _, files in sorted(os.walk(path)):
            for name in sorted(files):
                if NAME.match(name):
                    yield name, lambda file=os.path.join(folder, name): open(file, 'rb').read()
    else:
        pack = zipfile.ZipFile(path)
        for info in pack.infolist():
            name = info.filename.rsplit('/', 1)[-1]
            if NAME.match(name):
                yield name, lambda info=info: pack.read(info)


def header(width, height, levels, size):
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000  # caps, height, width, pixelformat, mipmapcount, linearsize
    pixel_format = struct.pack('<II4s5I', 32, 0x4, b'DX10', 0, 0, 0, 0, 0)
    caps = 0x1000 | (0x400008 if levels > 1 else 0)
    return (b'DDS ' + struct.pack('<7I44x', 124, flags, height, width, size, 0, levels) + pixel_format
            + struct.pack('<4I4x', caps, 0, 0, 0) + struct.pack('<5I', 98, 3, 0, 1, 0))  # BC7_UNORM, 2D


def convert(encode, uber, read):
    image = Image.open(io.BytesIO(read())).convert('RGBA')
    red, green, blue, alpha = image.split()
    image = Image.merge('RGBA', (red, green, blue, alpha.point(HALF)))
    width, height = image.size
    parts = []
    for level in range(LEVELS):
        if level and (max(width, height) >> level) == 0:
            break
        if level:
            # Farbe und Alpha getrennt gemittelt, wie es der Renderer bisher beim Verkleinern tat
            size = (max(1, width >> level), max(1, height >> level))
            image = Image.merge('RGBA', [band.resize(size, Image.BOX) for band in image.split()])
        blocks = ctypes.create_string_buffer(((image.width + 3) // 4) * ((image.height + 3) // 4) * 16)
        encode(image.tobytes(), image.width, image.height, blocks, uber)
        parts.append(blocks.raw)
    return header(width, height, len(parts), len(parts[0])) + b''.join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source')
    parser.add_argument('pack')
    parser.add_argument('--threads', type=int, default=max(1, (os.cpu_count() or 2) * 3 // 5))
    parser.add_argument('--uber', type=int, default=0, help='0 bis 4: höher ist langsamer und etwas genauer')
    parser.add_argument('--dll', default=os.path.join(HERE, '..', 'work', 'bc7pack.dll'))
    args = parser.parse_args()
    library = ctypes.CDLL(os.path.abspath(args.dll))
    library.bc7pack_init()
    encode = library.bc7pack_encode
    encode.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_char_p, ctypes.c_int]
    encode.restype = None
    count = 0
    with zipfile.ZipFile(args.pack, 'w', zipfile.ZIP_STORED) as pack, ThreadPoolExecutor(args.threads) as pool:  # ungepackt: so liest das Spiel am schnellsten
        todo = list(sources(args.source))
        for (name, _), data in zip(todo, pool.map(lambda entry: convert(encode, args.uber, entry[1]), todo)):
            pack.writestr(os.path.splitext(name)[0] + '.dds', data)
            count += 1
            if count % 100 == 0:
                print(f'{count}/{len(todo)}', flush=True)
    print(f'{count} Bilder, {os.path.getsize(args.pack) / 1048576:.1f} MB')
    return 0 if count else 1


if __name__ == '__main__':
    sys.exit(main())
