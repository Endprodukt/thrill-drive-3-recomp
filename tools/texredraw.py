"""Setzt Schriften exportierter Texturen neu, statt sie hochzurechnen (wie die Bildtexte der ID8-Übersetzung:
Original vermessen, mit einer passenden Schrift in hoher Auflösung neu setzen, Kontur nachbauen, an dieselbe Stelle).

  python tools/texredraw.py lines <liste.txt> <dump-ordner> <ziel-ordner>
      Sucht in jeder Textur der Liste (ein Dateiname je Zeile) Zeilen aus Zeichen: zusammenhängende Flächen einer
      Farbe, nebeneinander. Schreibt je Textur ein vergrößertes Bild mit nummerierten Zeilen und lines.json
      (je Textur: Nummer, Rahmen, Farbklasse, Zeichenrahmen). Was in einer Zeile steht, liest ein Mensch ab.

  python tools/texredraw.py apply <plan.json> <dump-ordner> <hochgerechnet-ordner> <ziel-ordner> [--sheet <ordner>]
      plan.json: { "tex_<Hash>.png": [ {"box": [x0, y0, x1, y1], "text": "PLAYER1234", ...}, ... ] }
        box     der Bereich im Original (Pixel), der nur diese Schrift enthält
        text    der Text von links nach rechts. Stimmt die Zahl seiner Zeichen (ohne Leerzeichen) mit den gefundenen
                Zeichen überein, wird jedes in seinen eigenen Rahmen gesetzt, sonst der Text als Ganzes in den Rahmen der Zeile
        seg     statt text: Ziffern einer Siebensegmentanzeige, sie werden aus Segmenten gezeichnet
        ink     statt text (true): die Form wird nur sauber nachgezogen
        ticks   statt text (true): eine runde Skala aus Strichen (Drehzahlmesser). Kreis, Winkel, Längen und Farben der
                Striche werden im Original gemessen, die Winkel auf gleiche Abstände gebracht und die Striche neu gezogen.
                Die Ziffern der Skala bekommen eigene text-Einträge danach
        vector  statt text (true): wie flat, dazu werden die Umrisse der Farbflächen begradigt: die Wellen des Hochrechnens
                verschwinden, gerade Kanten werden gerade, Ecken spitz, runde Flächen zu echten Ellipsen. Für Rahmen,
                Pfeile, Dreiecke, Zeiger. box darf fehlen
        flat    statt text (true): Grafik aus wenigen glatten Farben (Skalen, Zeiger, Symbole, Pfeile, auch japanische
                Schrift). Jeder Pixel des hochgerechneten Bildes bekommt die nächste Farbe des Originals, die Kanten werden
                geglättet: scharfe Formen in den Originalfarben, ohne Säume. box darf fehlen (ganze Textur). Hat das
                Original im Bereich zu viele Farben (Gemaltes, Verläufe, Fotos), bleibt er, wie er hochgerechnet wurde.
                flat-Bereiche stehen im Plan vor den Texten, die in ihnen liegen
        cls     Farbklasse der Füllung (aus lines.json), bei einem Verlauf über zwei Klassen eine Liste; oder fill: "white" / "red"
        glyphs  optional: die Zeichenrahmen (aus lines.json), sonst werden die Zeichen spaltenweise getrennt
        min     optional: kleinste Deckung, ab der neu gesetzt wird (sonst MIN_COVER); für sehr kleine Zeichen
        group   optional: Zeilen mit demselben Namen bekommen die Schrift der ersten dieser Zeilen (und, bei gleicher
                Farbklasse, ihre Farbe)
        font    optional: Dateiname einer Schrift; sonst die aus FONTS, deren Zeichen sich mit den Pixeln des Originals
                am besten decken. Eine variable Schrift mit Achsen: "bahnschrift.ttf@700,75" (Stärke, Breite)
        fonts   optional: eigene Auswahl statt FONTS
        force   optional (true): die Zeile wird in jedem Fall neu gesetzt, mit der Schrift, die am nächsten kommt. Der Text
                wird als Ganzes in den Rahmen seiner Füllung gesetzt (gleichmäßige Strichstärke); "|" trennt Stücke, die
                getrennt stehen (Wörter eines Blatts, Ziffern eines Rasters): die Füllung wird an ihren größten Lücken
                geteilt. Auf gemustertem Grund wird die alte Schrift herausgerechnet, ein Verlauf wird zu einer Farbe
        wipe    optional (true): der ganze Rahmen wird vorher mit der Farbe des Grunds gefüllt (kleine Schrift auf farbigem
                Schild, deren Randmischung sonst stehen bleibt; bei freistehender Schrift auch ein Rand darum)
        height  optional, mit force: alle Stücke der Zeile bekommen diese Höhe (Pixel des Originals) um die gemeinsame Mitte
        circle  optional: [x, y, Radius] im Original; nur Füllung in diesem Kreis zählt (Schrift in einem Ring gleicher Farbe)
        edge    optional: Breite der Kontur in Pixeln des Originals (0: keine), statt sie zu messen
      Der Rest der Textur kommt aus <hochgerechnet-ordner> (vierfache Größe). Eine Zeile auf gemustertem Grund oder mit
      einem Verlauf in der Füllung bleibt, wie sie hochgerechnet wurde. --sheet schreibt Vergleichsbilder: Original | hochgerechnet | neu gesetzt.

Braucht numpy, Pillow, OpenCV.
"""
import json
import os
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

SCALE = 4
MIN_COVER = 0.7   # deckt die beste Schrift das Original schlechter, bleibt die Zeile hochgerechnet
FONT_DIR = os.path.join(os.environ.get('WINDIR', 'C:/Windows'), 'Fonts')
FONTS = ['arialbd.ttf', 'ariblk.ttf', 'arial.ttf', 'impact.ttf', 'framd.ttf', 'tahomabd.ttf', 'verdanab.ttf', 'trebucbd.ttf', 'bahnschrift.ttf',
         'calibrib.ttf', 'segoeuib.ttf', 'timesbd.ttf', 'georgiab.ttf', 'courbd.ttf', 'consolab.ttf', 'micross.ttf', 'arialbi.ttf', 'ariali.ttf',
         'timesbi.ttf', 'times.ttf', 'verdana.ttf', 'tahoma.ttf']
SEGMENTS = {'0': 'abcdef', '1': 'bc', '2': 'abged', '3': 'abgcd', '4': 'fgbc', '5': 'afgcd', '6': 'afgedc', '7': 'abc', '8': 'abcdefg',
            '9': 'abfgc'}   # die Neun des Spiels hat unten keinen Balken


def colour_class(a):
    """Je Pixel eine Farbklasse: 0 durchsichtig, 1 dunkel, 2 hell/grau, 3.. Farbtöne in Schritten von 30 Grad."""
    hsv = cv2.cvtColor(np.ascontiguousarray(a[:, :, :3]), cv2.COLOR_RGB2HSV).astype(np.int32)
    cls = 3 + (((hsv[:, :, 0] * 2 + 15) % 360) // 30)
    cls[hsv[:, :, 1] < 70] = 2
    cls[hsv[:, :, 2] < 90] = 1
    cls[a[:, :, 3] <= 100] = 0
    return cls


def fill_mask(a, item):
    if 'cls' in item:
        return np.isin(colour_class(a), item['cls'])
    r, g, b, al = (a[:, :, i].astype(np.int32) for i in range(4))
    if item.get('fill') == 'red':
        return (al > 100) & (r > 150) & (g < 90) & (b < 90)
    return (al > 100) & (r + g + b > 420)


def find_lines(a):
    """Zeilen aus Zeichen: [(Farbklasse, [Zeichenrahmen])]."""
    cls, found = colour_class(a), []
    for c in np.unique(cls):
        if c < 2:
            continue
        mask = (cls == c).astype(np.uint8)
        count, _, stats, _ = cv2.connectedComponentsWithStats(mask, 8)
        parts = [[stats[i, 0], stats[i, 1], stats[i, 0] + stats[i, 2], stats[i, 1] + stats[i, 3]] for i in range(1, count)
                 if stats[i, 4] >= 3 and stats[i, 3] <= 90 and stats[i, 2] <= 110]
        # Punkte und Striche über oder unter ihrem Zeichen gehören dazu (i, j, :, !, ?, =)
        parts.sort(key=lambda b: -(b[3] - b[1]))
        glyphs = []
        for b in parts:
            for g in glyphs:
                overlap = min(b[2], g[2]) - max(b[0], g[0])
                gap = max(b[1] - g[3], g[1] - b[3])
                if overlap >= 0.6 * (b[2] - b[0]) and gap <= max(2, 0.45 * (g[3] - g[1])) and b[3] - b[1] <= 0.45 * (g[3] - g[1]):
                    g[0], g[1], g[2], g[3] = min(b[0], g[0]), min(b[1], g[1]), max(b[2], g[2]), max(b[3], g[3])
                    break
            else:
                glyphs.append(list(b))
        glyphs = sorted((g for g in glyphs if g[3] - g[1] >= 2), key=lambda g: g[0])
        lines = []
        for g in glyphs:
            for line in lines:
                top, bottom = min(x[1] for x in line), max(x[3] for x in line)
                height, last = bottom - top, line[-1]
                if g[1] >= top - 0.25 * height and g[3] <= bottom + 0.3 * height and g[0] - last[2] <= 1.3 * height and g[0] >= last[0] and \
                        (g[3] - g[1]) <= 1.25 * height:
                    line.append(g)
                    break
            else:
                lines.append([g])
        for line in lines:
            height = max(x[3] for x in line) - min(x[1] for x in line)
            tall = sum(g[3] - g[1] >= 0.55 * height for g in line)
            if tall == 1 and len(line) == 1:   # ein breites Stück: vielleicht ein Wort aus verschmolzenen Zeichen
                g = line[0]
                part = mask[g[1]:g[3], g[0]:g[2]]
                if not (g[2] - g[0] >= 1.5 * height and height <= 40 and 0.25 <= part.mean() <= 0.8):
                    continue
            elif tall < 2:
                continue
            if height >= 5:
                found.append((int(c), [[int(v) for v in g] for g in line]))
    found.sort(key=lambda l: (min(g[1] for g in l[1]) // 8, l[1][0][0]))
    return found


def cmd_lines(listing, dump, target):
    os.makedirs(target, exist_ok=True)
    result, zoom = {}, 5
    for name in open(listing).read().split():
        a = np.asarray(Image.open(os.path.join(dump, name)).convert('RGBA'))
        lines = find_lines(a)
        if not lines:
            continue
        page = Image.new('RGBA', (a.shape[1], a.shape[0]), (70, 40, 90, 255))
        page.alpha_composite(Image.fromarray(a))
        page = page.convert('RGB').resize((a.shape[1] * zoom, a.shape[0] * zoom), Image.NEAREST)
        draw = ImageDraw.Draw(page)
        font = ImageFont.truetype(os.path.join(FONT_DIR, 'arialbd.ttf'), 15)
        entries = []
        for number, (c, glyphs) in enumerate(lines):
            box = [min(g[0] for g in glyphs), min(g[1] for g in glyphs), max(g[2] for g in glyphs), max(g[3] for g in glyphs)]
            entries.append({'id': number, 'box': box, 'cls': c, 'glyphs': glyphs})
            draw.rectangle([box[0] * zoom - 2, box[1] * zoom - 2, box[2] * zoom + 1, box[3] * zoom + 1], outline=(0, 255, 255))
            draw.rectangle([box[0] * zoom - 2, box[1] * zoom - 17, box[0] * zoom + 22, box[1] * zoom - 2], fill=(0, 0, 0))
            draw.text((box[0] * zoom, box[1] * zoom - 18), str(number), font=font, fill=(255, 255, 0))
        result[name] = entries
        page.save(os.path.join(target, name))
    with open(os.path.join(target, 'lines.json'), 'w') as f:
        json.dump(result, f)
    print(len(result), 'Texturen mit Zeilen')


def columns(mask):
    """Spaltenweise getrennte Zeichen: [(x0, x1)]."""
    used, out, start = mask.any(axis=0), [], None
    for x, u in enumerate(list(used) + [False]):
        if u and start is None:
            start = x
        if not u and start is not None:
            out.append((start, x))
            start = None
    return out


def glyph(font, text, size):
    """Zeichen oder Wort als Maske (0..1), eng beschnitten, auf size (Breite, Höhe) gebracht."""
    im = Image.new('L', (300 + 260 * len(text), 600), 0)
    ImageDraw.Draw(im).text((150, 100), text, font=font, fill=255)
    box = im.getbbox()
    if not box:
        return np.zeros((size[1], size[0]), np.float32)
    return np.asarray(im.crop(box).resize(size, Image.LANCZOS), np.float32) / 255


def seven(ch, w, h):
    """Eine Siebensegmentziffer als Maske (0..1) der Größe w x h; eine schmale Fläche ist die Eins (nur die zwei Balken)."""
    q = 4   # Überabtastung
    W, H = w * q, h * q
    im = Image.new('L', (W, H), 0)
    d = ImageDraw.Draw(im)
    narrow = w < h * 0.3
    t = W if narrow else min(W * 0.26, H * 0.13)   # Balkendicke
    g = t * 0.12                                   # Lücke zwischen den Balken
    mid = H / 2

    def bar(x0, y0, x1, y1):   # Balken mit spitzen Enden zwischen zwei Achspunkten
        if y0 == y1:
            d.polygon([(x0 + g, y0), (x0 + g + t / 2, y0 - t / 2), (x1 - g - t / 2, y0 - t / 2), (x1 - g, y0), (x1 - g - t / 2, y0 + t / 2),
                       (x0 + g + t / 2, y0 + t / 2)], fill=255)
        else:
            d.polygon([(x0, y0 + g), (x0 + t / 2, y0 + g + t / 2), (x0 + t / 2, y1 - g - t / 2), (x0, y1 - g), (x0 - t / 2, y1 - g - t / 2),
                       (x0 - t / 2, y0 + g + t / 2)], fill=255)

    left, right, top, bottom = t / 2, W - t / 2, t / 2, H - t / 2
    if narrow:   # die Eins reicht über die ganze Höhe
        top, bottom = -t / 4, H + t / 4
    side = W / 2 if narrow else right
    for seg in SEGMENTS[ch]:
        if narrow and seg not in 'bc':
            continue
        if seg == 'a': bar(left, top, right, top)
        if seg == 'g': bar(left, mid, right, mid)
        if seg == 'd': bar(left, bottom, right, bottom)
        if seg == 'f': bar(left, top, left, mid)
        if seg == 'e': bar(left, mid, left, bottom)
        if seg == 'b': bar(side, top, 0, mid)
        if seg == 'c': bar(side, mid, 0, bottom)
    return np.asarray(im.resize((w, h), Image.LANCZOS), np.float32) / 255


def cover(font, boxes, texts, fill, least=0.3):
    """Wie gut die Schrift die Füllung deckt: Mittel über die Rahmen (je Rahmen ein Zeichen oder das ganze Wort); ein
    einzelnes Zeichen, das gar nicht passt (falsch gelesen), zieht den Wert unter jede Schwelle."""
    each = []
    for (x0, y0, x1, y1), text in zip(boxes, texts):
        m, o = glyph(font, text, (x1 - x0, y1 - y0)) > 0.5, fill[y0:y1, x0:x1]
        each.append((m & o).sum() / max(1, (m | o).sum()))
    return 0.0 if min(each) < least and len(each) > 1 else sum(each) / len(each)


def load_font(name):
    """Schrift nach Dateiname, bei variablen Schriften mit Achsen: "bahnschrift.ttf@700,75"."""
    file, _, axes = name.partition('@')
    path = os.path.join(FONT_DIR, file)
    if not os.path.exists(path):
        return None
    font = ImageFont.truetype(path, 200)
    if axes:
        font.set_variation_by_axes([float(v) for v in axes.split(',')])
    return font


def units(text, fill, box, height=None):
    """Der Text in Stücken ("|") und zu jedem der Rahmen seiner Füllung: geteilt wird an den größten Lücken. Mit height
    bekommen alle Stücke diese Höhe um die gemeinsame Mitte (Ziffern eines Satzes, die gleich groß sein müssen)."""
    x0, y0, x1, y1 = box
    parts = [t.strip() for t in text.split('|')]
    cols = columns(fill[y0:y1, x0:x1])
    if len(cols) < len(parts):
        return None, None
    cuts = sorted(sorted(range(len(cols) - 1), key=lambda i: cols[i][1] - cols[i + 1][0])[:len(parts) - 1])
    boxes, start = [], 0
    for end in cuts + [len(cols) - 1]:
        cx0, cx1 = cols[start][0], cols[end][1]
        rows = np.where(fill[y0:y1, x0 + cx0:x0 + cx1].any(axis=1))[0]
        boxes.append((x0 + cx0, y0 + rows[0], x0 + cx1, y0 + rows[-1] + 1))
        start = end + 1
    if height:
        middle = float(np.median([(b[1] + b[3]) / 2 for b in boxes]))
        top = int(round(middle - height / 2))
        boxes = [(b[0], top, b[2], top + height) for b in boxes]
    return boxes, parts


def pick_font(item, boxes, texts, fill):
    names = [item['font']] if item.get('font') else item.get('fonts') or FONTS
    best = (-1.0, None)
    for name in names:
        font = load_font(name)
        if font is None:
            continue
        value = cover(font, boxes, texts, fill, item.get('each', 0.3))
        if value > best[0]:
            best = (value, font, name)
    return best


def paint(out, f, region_box, colour, edge_colour, edge_width):
    """Setzt die Füllung f (0..1, Ausschnitt region_box des großen Bildes) mit Kontur über das Vorhandene."""
    ry0, ry1, rx0, rx1 = region_box
    region = out[ry0:ry1, rx0:rx1].astype(np.float32)

    def over(rgb, alpha):
        under = region[:, :, 3:4] / 255
        total = alpha + under * (1 - alpha)
        region[:, :, :3] = np.where(total > 0, (rgb * alpha + region[:, :, :3] * under * (1 - alpha)) / np.maximum(total, 1e-6), rgb)
        region[:, :, 3:4] = total * 255

    if edge_width:
        r = edge_width * SCALE
        k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1, 2 * r + 1))
        ring = cv2.GaussianBlur(cv2.dilate(f, k), (0, 0), 0.7)
        over(edge_colour[:3].astype(np.float32), (ring * float(edge_colour[3]) / 255)[:, :, None])
    over(colour[:3].astype(np.float32), f[:, :, None])
    out[ry0:ry1, rx0:rx1] = np.clip(region + 0.5, 0, 255).astype(np.uint8)


def flat(a, out, box, name):
    """Zieht den Bereich in den Farben des Originals nach. False, wenn das Original dort nicht aus glatten Farben besteht."""
    x0, y0, x1, y1 = box
    S = SCALE
    part = a[y0:y1, x0:x1].reshape(-1, 4).copy()
    part[part[:, 3] == 0] = 0
    colours, counts = np.unique(part, axis=0, return_counts=True)
    order = np.argsort(-counts)
    colours, counts = colours[order], counts[order]
    keep = counts >= max(3, len(part) * 0.0004)
    solid = part[:, 3] > 0
    if keep.sum() > 28 or solid.sum() == 0:
        print('%s flat %s: %d Farben, bleibt hochgerechnet' % (name[4:12], box, keep.sum()))
        return False
    palette = colours[keep].astype(np.float32)
    covered = counts[keep].sum() / len(part)
    if covered < 0.93:
        print('%s flat %s: nur %.0f%% in glatten Farben, bleibt hochgerechnet' % (name[4:12], box, covered * 100))
        return False
    if not (palette[:, 3] == 0).any():
        palette = np.vstack([palette, np.zeros((1, 4), np.float32)])

    def pre(c):   # Farbe mal Deckung: Durchsichtiges hat keine Farbe
        c = c.astype(np.float32)
        return np.concatenate([c[..., :3] * c[..., 3:4] / 255, c[..., 3:4]], axis=-1)

    region = pre(out[y0 * S:y1 * S, x0 * S:x1 * S])
    pal = pre(palette)
    best = np.full(region.shape[:2], 1e12, np.float32)
    index = np.zeros(region.shape[:2], np.int32)
    for i, c in enumerate(pal):
        d = ((region - c) ** 2).sum(axis=2)
        closer = d < best
        best[closer], index[closer] = d[closer], i
    total = np.zeros(region.shape, np.float32)
    weight = np.zeros(region.shape[:2], np.float32)
    for i, c in enumerate(pal):
        m = (index == i).astype(np.float32)
        if not m.any():
            continue
        m = np.clip((cv2.GaussianBlur(m, (0, 0), 0.8) - 0.5) * 2 + 0.5, 0, 1)   # Kante glätten, dann wieder schärfen (dünne Striche bleiben)
        total += m[:, :, None] * c
        weight += m
    weight = np.maximum(weight, 1e-6)[:, :, None]
    total /= weight
    alpha = total[:, :, 3:4]
    rgb = np.where(alpha > 0.5, total[:, :, :3] * 255 / np.maximum(alpha, 0.5), out[y0 * S:y1 * S, x0 * S:x1 * S, :3])
    out[y0 * S:y1 * S, x0 * S:x1 * S] = np.clip(np.concatenate([rgb, alpha], axis=2) + 0.5, 0, 255).astype(np.uint8)
    return True


def flat_palette(a, box, name, what):
    """Die glatten Farben des Originals im Bereich (durchsichtig zuerst) oder None."""
    x0, y0, x1, y1 = box
    part = a[y0:y1, x0:x1].reshape(-1, 4).copy()
    part[part[:, 3] == 0] = 0
    colours, counts = np.unique(part, axis=0, return_counts=True)
    order = np.argsort(-counts)
    colours, counts = colours[order], counts[order]
    keep = counts >= max(3, len(part) * 0.0004)
    if keep.sum() > 28 or counts[keep].sum() < 0.93 * len(part):
        print('%s %s %s: %d Farben, %.0f%% glatt, bleibt hochgerechnet' % (name[4:12], what, box, keep.sum(), counts[keep].sum() * 100 / len(part)))
        return None
    palette = colours[keep]
    if not (palette[:, 3] == 0).any():
        palette = np.vstack([palette, np.zeros((1, 4), np.uint8)])
    return palette


def smooth_outline(points, S):
    """Umriss (Pixelkanten, große Koordinaten) -> Vieleck: Stufen weg, Ecken spitz, Bögen rund."""
    pts = cv2.approxPolyDP(points.astype(np.float32), 0.8 * S, True).reshape(-1, 2)
    if len(pts) < 3:
        return pts
    for _ in range(3):   # flache Knicke runden (Chaikin), scharfe Ecken stehen lassen
        nxt, prv = np.roll(pts, -1, axis=0), np.roll(pts, 1, axis=0)
        u, v = pts - prv, nxt - pts
        turn = np.abs(np.degrees(np.arctan2(u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0], (u * v).sum(axis=1))))
        new = []
        for i, p in enumerate(pts):
            if 4 < turn[i] < 50 and min(np.hypot(*u[i]), np.hypot(*v[i])) < 6 * S:
                new.append(p - u[i] * 0.25)
                new.append(p + v[i] * 0.25)
            else:
                new.append(p)
        pts = np.array(new)
    return pts


def vector(a, out, box, name):
    """Wie flat, dazu werden die Umrisse der Farbflächen begradigt (Wellen des Hochrechnens weg, Ecken spitz, runde
    Flächen zu echten Ellipsen). False, wenn der Bereich nicht aus glatten Farben besteht."""
    palette = flat_palette(a, box, name, 'vector')
    if palette is None:
        return False
    x0, y0, x1, y1 = box
    S, q = SCALE, 2
    h, w = (y1 - y0) * S, (x1 - x0) * S

    def pre(c):
        c = np.asarray(c, np.float32)
        return np.concatenate([c[..., :3] * c[..., 3:4] / 255, c[..., 3:4]], axis=-1)

    pal = pre(palette)
    region = pre(out[y0 * S:y1 * S, x0 * S:x1 * S])
    best = np.full((h, w), 1e12, np.float32)
    index = np.zeros((h, w), np.int32)
    for i, c in enumerate(pal):
        d = ((region - c) ** 2).sum(axis=2)
        closer = d < best
        best[closer], index[closer] = d[closer], i
    total = np.zeros((h, w, 4), np.float32)
    weight = np.zeros((h, w), np.float32)
    soft = np.zeros((h, w, 4), np.float32)
    soft_weight = np.zeros((h, w), np.float32)
    for i, c in enumerate(pal):
        mask = (index == i).astype(np.uint8)
        if not mask.any():
            continue
        m = np.clip((cv2.GaussianBlur(mask.astype(np.float32), (0, 0), 0.8) - 0.5) * 2 + 0.5, 0, 1)
        soft += m[:, :, None] * c
        soft_weight += m
        big = cv2.resize(mask, (w * q, h * q), interpolation=cv2.INTER_NEAREST)
        contours, hierarchy = cv2.findContours(big, cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
        layer = np.zeros((h * q, w * q), np.uint8)
        for n in sorted(range(len(contours)), key=lambda n: hierarchy[0][n][3] >= 0):   # erst außen füllen, dann Löcher leeren
            hole = hierarchy[0][n][3] >= 0
            pts = contours[n].reshape(-1, 2)
            if cv2.contourArea(contours[n]) < (2.5 * S * q) ** 2:   # Kleines und Dünnes bleibt, wie es ist
                cv2.fillPoly(layer, [pts], 0 if hole else 255)   # drawContours ginge je Aufruf die ganze Liste durch
                continue
            shape = None
            if len(pts) >= 40 * q and not hole:
                (ex, ey), (ea, eb), et = cv2.fitEllipse(pts)
                if max(ea, eb) < 1.6 * min(ea, eb):
                    bx, by, bw, bh = cv2.boundingRect(pts)   # nur im Rahmen der Fläche vergleichen
                    bx, by = bx - 4, by - 4
                    test = np.zeros((bh + 8, bw + 8), np.uint8)
                    cv2.ellipse(test, ((ex - bx, ey - by), (ea, eb), et), 1, -1)
                    same = np.zeros_like(test)
                    cv2.fillPoly(same, [pts - (bx, by)], 1)
                    if (test != same).sum() < 0.03 * same.sum():
                        shape = ((ex, ey), (ea, eb), et)
            if shape:
                cv2.ellipse(layer, shape, 255, -1, cv2.LINE_AA)
            else:
                poly = smooth_outline(pts, S * q * 0.55)
                if len(poly) >= 3:
                    cv2.fillPoly(layer, [np.round(poly * 16).astype(np.int32)], 0 if hole else 255, cv2.LINE_AA, 4)
        m = cv2.resize(layer, (w, h), interpolation=cv2.INTER_AREA).astype(np.float32) / 255
        total += m[:, :, None] * c
        weight += m
    soft /= np.maximum(soft_weight, 1e-6)[:, :, None]
    lack = np.clip(1 - weight, 0, 1)[:, :, None]   # wo die begradigten Flächen nicht aneinanderstoßen: das geglättete Bild
    total = (total + soft * lack) / np.maximum(weight[:, :, None] + lack, 1e-6)
    alpha = total[:, :, 3:4]
    rgb = np.where(alpha > 0.5, total[:, :, :3] * 255 / np.maximum(alpha, 0.5), out[y0 * S:y1 * S, x0 * S:x1 * S, :3])
    out[y0 * S:y1 * S, x0 * S:x1 * S] = np.clip(np.concatenate([rgb, alpha], axis=2) + 0.5, 0, 255).astype(np.uint8)
    return True


def ticks(a, out, box, name):
    """Zieht die Striche einer runden Skala neu. Gemessen wird im Original."""
    x0, y0, x1, y1 = box
    S = SCALE
    part = a[y0:y1, x0:x1].astype(np.int32)
    r, g, b, al = (part[:, :, i] for i in range(4))
    red = (al > 150) & (r > 120) & (g < 80) & (b < 80)
    ink = ((al > 150) & (r + g + b > 300)) | red
    ys, xs = np.where(ink)
    hull = cv2.convexHull(np.stack([xs, ys], axis=1).astype(np.float32)).reshape(-1, 2)
    # Kreis durch die äußeren Enden der Striche
    A = np.column_stack([hull[:, 0], hull[:, 1], np.ones(len(hull))])
    sol = np.linalg.lstsq(A, -(hull ** 2).sum(axis=1), rcond=None)[0]
    cx, cy = -sol[0] / 2, -sol[1] / 2
    R = float(np.sqrt(cx * cx + cy * cy - sol[2])) + 0.5
    rad = np.hypot(xs + 0.5 - cx, ys + 0.5 - cy)
    ang = np.degrees(np.arctan2(ys + 0.5 - cy, xs + 0.5 - cx)) % 360
    scale = rad >= R - 10.5   # weiter innen stehen die Ziffern
    ring = scale & (rad >= R - 2.5)
    # die Lücke der Skala (unten) an den Anfang drehen, dann sind die Striche Läufe im Winkelprofil
    occupied = np.zeros(720, bool)
    occupied[(ang[ring] * 2).astype(int) % 720] = True
    gaps = [(n, i) for i in range(720) for n in [next(k for k in range(1, 721) if occupied[(i + k) % 720])] if not occupied[i]]
    start = max(gaps)[1] / 2 + 0.25 if gaps else 0.0
    rel = (ang - start) % 360
    order = np.argsort(rel[ring])
    angles, run = [], [rel[ring][order[0]]]
    for v in rel[ring][order][1:]:
        if v - run[-1] > 1.6:
            angles.append(np.mean(run))
            run = []
        run.append(v)
    angles.append(np.mean(run))
    angles = np.array(angles)
    step = np.median(np.diff(angles))
    index = np.round((angles - angles[0]) / step)
    if len(set(index)) == len(index):   # gleiche Abstände
        slope, first = np.polyfit(index, angles, 1)
        index = np.arange(index.max() + 1)
        angles = first + slope * index
        step = slope
    inner, is_red = [], []
    for t in angles:
        near = scale & (np.abs((rel - t + 180) % 360 - 180) <= step * 0.45)
        inner.append(rad[near].min() if near.any() else R - 3)
        is_red.append(red[ys[near], xs[near]].mean() > 0.5 if near.any() else False)
    inner = np.array(inner)
    major = inner < (inner.min() + inner.max()) / 2
    if major.all() or not major.any():
        major[:] = False
    elif len(angles) > 10:   # lange Striche stehen in gleichen Abständen: der häufigste Abstand und Versatz gilt für alle
        gaps = np.diff(np.where(major)[0])
        gaps = gaps[gaps > 1]
        if len(gaps):
            every = int(np.bincount(gaps).argmax())
            offset = int(np.bincount(np.where(major)[0] % every).argmax())
            major = np.arange(len(angles)) % every == offset
    lengths = {True: R - np.median(inner[major]) + 0.5 if major.any() else 0, False: R - np.median(inner[~major]) + 0.5}
    white = part[ink & ~red]
    white = np.median(white[white[:, :3].sum(axis=1) >= np.percentile(white[:, :3].sum(axis=1), 70)], axis=0)
    crimson = part[red][part[red][:, 0].argmax()] if red.any() else white
    ground = part[~cv2.dilate(ink.astype(np.uint8), np.ones((3, 3), np.uint8)).astype(bool)]
    shades, counts = np.unique(ground.reshape(-1, 4), axis=0, return_counts=True)
    base = shades[counts.argmax()]
    # alte Striche weg
    old = np.zeros(part.shape[:2], np.uint8)
    old[ys[scale], xs[scale]] = 255
    old = cv2.dilate(cv2.resize(old, None, fx=S, fy=S, interpolation=cv2.INTER_NEAREST), np.ones((2 * S + 1, 2 * S + 1), np.uint8)) > 0
    region = out[y0 * S:y1 * S, x0 * S:x1 * S]
    region[old] = base
    q = 4   # Überabtastung
    for colour, chosen in ((white, [i for i in range(len(angles)) if not is_red[i]]), (crimson, [i for i in range(len(angles)) if is_red[i]])):
        im = Image.new('L', (region.shape[1] * q, region.shape[0] * q), 0)
        d = ImageDraw.Draw(im)
        for i in chosen:
            t = np.radians(angles[i] + start)
            ux, uy = np.cos(t), np.sin(t)
            w = 0.62 if major[i] else 0.5   # halbe Strichbreite in Pixeln des Originals
            pts = []
            for rr, side in ((R, 1), (R, -1), (R - lengths[bool(major[i])], -1), (R - lengths[bool(major[i])], 1)):
                pts.append(((cx + ux * rr - uy * w * side) * S * q, (cy + uy * rr + ux * w * side) * S * q))
            d.polygon(pts, fill=255)
        f = np.asarray(im.resize((region.shape[1], region.shape[0]), Image.LANCZOS), np.float32) / 255
        paint(out, f, (y0 * S, y1 * S, x0 * S, x1 * S), np.array(colour, np.uint8), None, 0)
    print('%s Skala: Mitte %.1f/%.1f Radius %.1f, %d Striche (%d lange), Schritt %.2f Grad' % (name[4:12], x0 + cx, y0 + cy, R, len(angles), major.sum(), step))


def redraw(name, items, dump, upscaled):
    a = np.asarray(Image.open(os.path.join(dump, name)).convert('RGBA'))
    out = np.asarray(Image.open(os.path.join(upscaled, name)).convert('RGBA')).copy()
    S = SCALE
    dark = (a[:, :, 3] > 100) & (a[:, :, :3].max(axis=2) < 110)
    group_font, group_colour = {}, {}
    for item in items:
        if item.get('ticks'):
            ticks(a, out, item['box'], name)
            continue
        if item.get('vector'):
            vector(a, out, item.get('box') or [0, 0, a.shape[1], a.shape[0]], name)
            continue
        if item.get('flat'):
            flat(a, out, item.get('box') or [0, 0, a.shape[1], a.shape[0]], name)
            continue
        x0, y0, x1, y1 = item['box']
        fill = np.zeros(a.shape[:2], bool)
        fill[y0:y1, x0:x1] = fill_mask(a, item)[y0:y1, x0:x1]
        if item.get('circle'):   # Schrift in einem Ring derselben Farbe: nur, was innen liegt
            cx, cy, r = item['circle']
            yy, xx = np.mgrid[:a.shape[0], :a.shape[1]]
            fill &= (xx - cx) ** 2 + (yy - cy) ** 2 < r * r
        if not fill.any():
            print('%s %r: keine Füllung im Bereich' % (name[4:12], item.get('text')))
            continue
        # Kontur: Dunkles dicht an der Füllung
        near = cv2.dilate(fill.astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
        edge = dark & near & ~fill
        edge_width, edge_colour = 0, None
        if edge.sum() >= fill.sum() * 0.15:
            away = cv2.distanceTransform((~fill).astype(np.uint8), cv2.DIST_L2, 3)
            wide = dark & (away <= 3.5) & ~fill
            edge_colour = np.median(a[edge], axis=0).astype(np.uint8)
            edge_width = int(min(3, max(1, round(float(np.percentile(away[wide], 80))))))
            # dicke Kontur: so viele Ringe um die Füllung, wie durchgehend dunkel sind; ist es auch weit außen noch
            # dunkel, ist das der Grund und keine Kontur
            rings = 0
            while rings < 7:
                ring = (away > rings) & (away <= rings + 1) & ~fill
                if not ring.any() or (dark & ring).sum() < 0.6 * ring.sum():
                    break
                rings += 1
            if edge_width < rings < 7:
                edge_width = rings
                edge = dark & (away <= rings + 1.5) & ~fill   # die alte ganz erfassen, damit nichts von ihr stehen bleibt
        if 'edge' in item:
            edge_width = item['edge']
            edge = dark & (cv2.distanceTransform((~fill).astype(np.uint8), cv2.DIST_L2, 3) <= edge_width + 0.5) & ~fill
            edge_colour = np.median(a[edge], axis=0).astype(np.uint8) if edge.any() else np.array([0, 0, 0, 255], np.uint8)
        # Grund: was im Bereich weder Schrift noch Kontur ist; durchsichtig oder einfarbig, sonst bleibt die Zeile
        box = np.zeros(a.shape[:2], bool)
        box[y0:y1, x0:x1] = True
        k = 2 * edge_width + 3
        ground = a[box & ~cv2.dilate(fill.astype(np.uint8), np.ones((k, k), np.uint8)).astype(bool)]
        if len(ground) == 0 or (ground[:, 3] <= 100).mean() > 0.7:
            clear = ground[ground[:, 3] <= 100] if len(ground) else ground
            base = np.median(clear, axis=0).astype(np.uint8) if len(clear) else np.zeros(4, np.uint8)
        elif ground[:, :3].astype(np.float32).std(axis=0).max() < 16:
            base = np.median(ground, axis=0).astype(np.uint8)
        elif item.get('wipe'):
            base = np.median(ground, axis=0).astype(np.uint8)
        elif item.get('force'):
            base = None   # die alte Schrift wird aus dem Grund herausgerechnet
        else:
            print('%s %r: gemusterter Grund, bleibt hochgerechnet' % (name[4:12], item.get('text')))
            continue
        # die Farbe der Füllung: die Pixel, die sich am stärksten von Kontur oder Grund abheben (nicht die Randmischung)
        inks = a[fill]
        ref = edge_colour if edge_width else (base if base is not None and base[3] else None)
        if ref is not None:
            far = np.abs(inks[:, :3].astype(np.int32) - ref[:3].astype(np.int32)).sum(axis=1)
            colour = np.median(inks[far >= np.percentile(far, 65)], axis=0).astype(np.uint8)
        else:
            shades, counts = np.unique(inks, axis=0, return_counts=True)
            colour = shades[counts.argmax()]
        if (np.abs(inks[:, :3].astype(np.int32) - colour[:3].astype(np.int32)).max(axis=1) <= 60).mean() < 0.4 and not item.get('force'):
            print('%s %r: Verlauf in der Füllung, bleibt hochgerechnet' % (name[4:12], item.get('text')))
            continue
        if item.get('group') and 'cls' in item:   # Zeilen einer Gruppe in derselben Farbklasse: eine Farbe
            colour = group_colour.setdefault((item['group'], item['cls']), colour)
        if base is not None and base[3] == 0:
            base[:3] = colour[:3]

        layer = np.zeros((a.shape[0] * S, a.shape[1] * S), np.float32)   # die neue Füllung
        text = item.get('text') or item.get('seg')
        if text:
            boxes = [tuple(g) for g in item['glyphs']] if item.get('glyphs') else None
            if boxes is None:
                boxes = []
                for cx0, cx1 in columns(fill[y0:y1, x0:x1]):
                    rows = np.where(fill[y0:y1, x0 + cx0:x0 + cx1].any(axis=1))[0]
                    boxes.append((x0 + cx0, y0 + rows[0], x0 + cx1, y0 + rows[-1] + 1))
            if item.get('seg'):
                if len(boxes) != len(text):
                    raise SystemExit('%s %r: %d Ziffern gefunden' % (name, text, len(boxes)))
                for (gx0, gy0, gx1, gy1), ch in zip(boxes, text):
                    layer[gy0 * S:gy1 * S, gx0 * S:gx1 * S] = seven(ch, (gx1 - gx0) * S, (gy1 - gy0) * S)
            elif item.get('force'):
                boxes, texts = units(text, fill, item['box'], item.get('height'))
                if boxes is None:
                    print('%s %r: weniger Stücke in der Füllung als im Text, bleibt hochgerechnet' % (name[4:12], text))
                    continue
                if item.get('group') and item['group'] in group_font:
                    item = dict(item, font=group_font[item['group']])
                value, font, font_name = pick_font(item, boxes, texts, fill)
                if item.get('group'):
                    group_font.setdefault(item['group'], font_name)
                print('%s %-26s %-16s gesetzt Deckung %.2f' % (name[4:12], text[:26], font_name, value))
                for (gx0, gy0, gx1, gy1), t in zip(boxes, texts):
                    layer[gy0 * S:gy1 * S, gx0 * S:gx1 * S] = glyph(font, t, ((gx1 - gx0) * S, (gy1 - gy0) * S))
            else:
                texts = list(text.replace(' ', ''))
                if len(boxes) != len(texts):   # verschmolzene Zeichen: das Wort als Ganzes in den Rahmen der Füllung
                    ys, xs = np.where(fill)
                    boxes, texts = [(xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)], [text]
                if item.get('group') and item['group'] in group_font:   # Zeilen einer Gruppe: eine Schrift
                    item = dict(item, font=group_font[item['group']])
                value, font, font_name = pick_font(item, boxes, texts, fill)
                if item.get('group'):
                    group_font.setdefault(item['group'], font_name)
                print('%s %-26s %-16s %s Deckung %.2f%s' % (name[4:12], text[:26], font_name, 'Wort   ' if len(texts) == 1 and len(text) > 1 else 'Zeichen',
                                                          value, '' if value >= item.get('min', MIN_COVER) else '  zu wenig, bleibt hochgerechnet'))
                if value < item.get('min', MIN_COVER):
                    continue
                for (gx0, gy0, gx1, gy1), t in zip(boxes, texts):
                    layer[gy0 * S:gy1 * S, gx0 * S:gx1 * S] = glyph(font, t, ((gx1 - gx0) * S, (gy1 - gy0) * S))
        else:   # nachziehen: die Form des hochgerechneten Bildes, mit harter, geglätteter Kante
            up = cv2.GaussianBlur(fill_mask(out, item).astype(np.float32), (0, 0), 1.2)
            layer[y0 * S:y1 * S, x0 * S:x1 * S] = np.clip((up[y0 * S:y1 * S, x0 * S:x1 * S] - 0.5) * 4 + 0.5, 0, 1)

        # die hochgerechnete Schrift samt ihrem Rand weg, dann die neue darüber
        old = cv2.resize(((fill | edge) * 255).astype(np.uint8), (a.shape[1] * S, a.shape[0] * S), interpolation=cv2.INTER_NEAREST)
        old = cv2.dilate(old, np.ones((2 * S + 1, 2 * S + 1), np.uint8))
        if base is None:
            m = 6 * S
            ys, xs = np.where(old > 0)
            sy, sx = slice(max(0, ys.min() - m), ys.max() + m), slice(max(0, xs.min() - m), xs.max() + m)
            for c in range(4):
                out[sy, sx, c] = cv2.inpaint(np.ascontiguousarray(out[sy, sx, c]), old[sy, sx], 2 * S, cv2.INPAINT_TELEA)
        else:
            out[old > 0] = base
            if item.get('wipe'):
                m = (edge_width + 3) * S if base[3] == 0 else 0   # freistehende Schrift: auch die Reste ihrer alten Kontur
                out[max(0, y0 * S - m):y1 * S + m, max(0, x0 * S - m):x1 * S + m] = base
        pad = (edge_width + 1) * S
        region_box = (max(0, y0 * S - pad), min(out.shape[0], y1 * S + pad), max(0, x0 * S - pad), min(out.shape[1], x1 * S + pad))
        paint(out, layer[region_box[0]:region_box[1], region_box[2]:region_box[3]], region_box, colour, edge_colour, edge_width)
    return a, out


def cmd_apply(plan, dump, upscaled, target, sheet=None):
    os.makedirs(target, exist_ok=True)
    for name, items in json.load(open(plan, encoding='utf-8')).items():
        a, out = redraw(name, items, dump, upscaled)
        Image.fromarray(out).save(os.path.join(target, name))
        if sheet:   # Original (vergrößert) | hochgerechnet | neu gesetzt
            os.makedirs(sheet, exist_ok=True)
            h, w = out.shape[:2]
            page = Image.new('RGBA', (w * 3 + 16, h), (70, 40, 90, 255))
            for i, im in enumerate((Image.fromarray(a).resize((w, h), Image.NEAREST), Image.open(os.path.join(upscaled, name)).convert('RGBA'),
                                    Image.fromarray(out))):
                page.alpha_composite(im, (i * (w + 8), 0))
            page.convert('RGB').save(os.path.join(sheet, name))


if __name__ == '__main__':
    args = sys.argv[1:]
    sheet = None
    if '--sheet' in args:
        i = args.index('--sheet')
        sheet = args[i + 1]
        del args[i:i + 2]
    if len(args) == 4 and args[0] == 'lines':
        cmd_lines(*args[1:])
    elif len(args) == 5 and args[0] == 'apply':
        cmd_apply(*args[1:], sheet=sheet)
    else:
        raise SystemExit(__doc__)
