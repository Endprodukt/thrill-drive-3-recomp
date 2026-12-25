"""Bereitet exportierte Texturen (textures/dump) für das Hochrechnen vor, wie beim MidV Recomp.

  python tools/texprep.py <dump-ordner> <arbeitsordner>

Schreibt <arbeitsordner>/src (die Bilder; durchsichtige Pixel bekommen die Farbe der sichtbaren Nachbarn, acht Pixel tief,
ihr Alpha bleibt 0 - sonst zieht das Modell die Farbe von Paletteneintrag 0 als Saum in die Kante) und classes.txt
("datei klasse farben flach"): photo oder drawn, an der Zahl der Farben und daran, wie oft ein Pixel seinem rechten
Nachbarn gleicht. Hochgerechnet wird mit upscale.py des MidV Recomp (chaiNNers Python): photo mit 4x-UltraSharpV2,
drawn mit 4xHDcube4, die Transparenz mit 4xHDcube-Alpha. Braucht numpy und Pillow.
"""
import os
import sys

import numpy as np
from PIL import Image


def bleed(a, depth=8):
    rgb, known = a[:, :, :3].copy(), a[:, :, 3] > 0
    if known.all() or not known.any():
        return a
    for _ in range(depth):
        total, count = np.zeros(rgb.shape, np.int32), np.zeros(known.shape, np.int32)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            k, c = np.roll(known, (dy, dx), (0, 1)), np.roll(rgb, (dy, dx), (0, 1))
            total += c * k[:, :, None]
            count += k
        new = ~known & (count > 0)
        if not new.any():
            break
        rgb[new] = (total[new] // count[new][:, None]).astype(np.uint8)
        known = known | new
    return np.dstack([rgb, a[:, :, 3]])


def main(dump, work):
    os.makedirs(os.path.join(work, 'src'), exist_ok=True)
    rows = []
    for f in sorted(os.listdir(dump)):
        if not f.endswith('.png'):
            continue
        a = np.asarray(Image.open(os.path.join(dump, f)).convert('RGBA'))
        vis = a[:, :, 3] > 0
        rgb = (a[:, :, 0].astype(np.int32) << 16) | (a[:, :, 1].astype(np.int32) << 8) | a[:, :, 2]
        cols = len(np.unique(rgb[vis])) if vis.any() else 0
        both = vis[:, 1:] & vis[:, :-1]
        flat = float((rgb[:, 1:] == rgb[:, :-1])[both].mean()) if both.any() else 1.0
        rows.append('%s %s %d %.3f %d %d' % (f, 'photo' if cols >= 48 and flat < 0.45 else 'drawn', cols, flat, a.shape[1], a.shape[0]))
        Image.fromarray(bleed(a)).save(os.path.join(work, 'src', f))
    with open(os.path.join(work, 'classes.txt'), 'w') as o:
        o.write('\n'.join(rows) + '\n')
    print(sum(' photo ' in r for r in rows), 'photo,', sum(' drawn ' in r for r in rows), 'drawn')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
