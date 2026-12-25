"""Macht aus einem Ordner mit Texturen (tex_<Hash>.png, auch in Unterordnern) ein kleines Texturpack.

  python tools/texpack.py <Ordner> <Pack.zip> [--quality 90] [--lossless]

Jedes Bild wird als WebP gespeichert: verlustbehaftet in der genannten Qualität (Vorgabe 90; die Transparenz bleibt
dabei verlustfrei) oder mit --lossless ganz ohne Verlust. Das ZIP gehört nach textures/replace neben dem Spiel.
Braucht Pillow (pip install pillow).
"""
import argparse
import io
import os
import re
import sys
import zipfile

from PIL import Image

NAME = re.compile(r'^tex_[0-9a-f]{16}\.(png|webp)$', re.I)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder')
    parser.add_argument('pack')
    parser.add_argument('--quality', type=int, default=90)
    parser.add_argument('--lossless', action='store_true')
    args = parser.parse_args()
    count = before = 0
    with zipfile.ZipFile(args.pack, 'w', zipfile.ZIP_STORED) as pack:  # WebP ist schon gepackt
        for folder, _, files in sorted(os.walk(args.folder)):
            for name in sorted(files):
                if not NAME.match(name):
                    continue
                path = os.path.join(folder, name)
                before += os.path.getsize(path)
                image = Image.open(path).convert('RGBA')
                data = io.BytesIO()
                # exact: die Farbe unter durchsichtigen Pixeln bleibt, sonst entstehen beim Filtern dunkle Ränder
                image.save(data, 'WEBP', lossless=args.lossless, quality=100 if args.lossless else args.quality, method=4, exact=True)   # method 6: kaum kleiner, dreimal so lange
                pack.writestr(os.path.splitext(name)[0] + '.webp', data.getvalue())
                count += 1
    after = os.path.getsize(args.pack)
    print(f'{count} Bilder, {before / 1048576:.1f} MB -> {after / 1048576:.1f} MB')
    return 0 if count else 1


if __name__ == '__main__':
    sys.exit(main())
