"""Baut Straßentexturen neu auf, statt ihr Pixelrauschen hochzurechnen.

  python tools/roadtex.py <Ordner mit Originalen> <Zielordner> [--only liste.json] [--width 1024] [--paving liste.json] [--grain 7] [--marks formen.json]

Vom Original (tex_<Hash>.png) bleiben Farbe, Fahrspuren, Flecken, Längsfugen und Markierungen. Die Körnung des Asphalts
kommt neu dazu: fein, schwach, auf allen Straßen gleich groß und ohne Naht an den Kachelkanten. Markierungen bekommen
glatte Kanten und eine ruhige Fläche. Bilder aus --paving bekommen kleine Pflastersteine statt Asphalt.
Bilder mit Transparenz bleiben aus.
--marks nennt je Bild alle Markierungen als Formen in Pixeln des Originals, für Bilder, deren Striche sich nicht sicher
erkennen lassen: {"tex_...png": [[x0, y0, x1, y1], [[x, y], [x, y], [x, y], ...]]} (Rechteck oder Vieleck).
Das Ergebnis geht mit tools/texpack.py oder tools/texbc7.py in ein Pack. Braucht numpy, scipy und Pillow.
"""
import argparse
import json
import os

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd

LUMA = np.array([0.299, 0.587, 0.114])


def smoothstep(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def modes(image):
    """Je Achse: läuft das Bild über die Kante weiter (Kachel) oder endet es dort?"""
    result = []
    for axis in (0, 1):
        g = np.moveaxis(image, axis, 0)
        seam = np.abs(g[0] - g[-1]).mean()
        inside = np.abs(np.diff(g, axis=0)).mean()
        result.append('wrap' if seam < 2.5 * inside + 2 else 'nearest')
    return result


def blur(image, sigma, mode):
    extra = [0] * (image.ndim - 2)
    return nd.gaussian_filter(image, [sigma, sigma] + extra, mode=mode + ['nearest'] * len(extra))


def lowest(image, percent, size, mode):
    """Perzentil der Umgebung (scipy kennt hier nur eine Randregel für beide Achsen, daher der eigene Rand)."""
    pad = size // 2
    for axis in (0, 1):
        width = [(0, 0), (0, 0)]
        width[axis] = (pad, pad)
        image = np.pad(image, width, mode='wrap' if mode[axis] == 'wrap' else 'edge')
    return nd.percentile_filter(image, percent, size=size)[pad:-pad, pad:-pad]


def enlarge(image, factor, mode):
    """Kubisch vergrößern, Pixelmitten bleiben an ihrem Ort, Kacheln passen weiter aneinander."""
    pad = 4
    for axis in (0, 1):
        width = [(0, 0)] * image.ndim
        width[axis] = (pad, pad)
        image = np.pad(image, width, mode='wrap' if mode[axis] == 'wrap' else 'edge')
    h, w = image.shape[:2]
    y = (np.arange((h - 2 * pad) * factor) + 0.5) / factor - 0.5 + pad
    x = (np.arange((w - 2 * pad) * factor) + 0.5) / factor - 0.5 + pad
    grid = np.meshgrid(y, x, indexing='ij')
    if image.ndim == 2:
        return nd.map_coordinates(image, grid, order=3, mode='nearest')
    return np.stack([nd.map_coordinates(image[..., c], grid, order=3, mode='nearest') for c in range(image.shape[2])], -1)


def noise(shape, sigma, seed):
    """Rauschen ohne Naht, Mittel 0, Streuung 1."""
    field = nd.gaussian_filter(np.random.default_rng(seed).standard_normal(shape), sigma, mode='wrap')
    return (field - field.mean()) / field.std()


def asphalt(shape):
    """Feine Körnung (Streuung 1): dicht beieinander liegende Steinchen, wenige helle, wenige Poren."""
    fine = 0.75 * noise(shape, 0.6, 1) + 0.55 * noise(shape, 1.1, 2) + 0.25 * noise(shape, 2.4, 3)
    fine /= fine.std()
    fine = np.where(fine > 0, fine * 1.1, fine * 0.9)
    return fine - fine.mean()


def paintOf(image, mode):
    """Anteil Markierung je Pixel des Originals (0 bis 1)."""
    light = image @ LUMA
    size = max(9, image.shape[1] // 6) | 1
    ground = blur(lowest(light, 12, size, mode), size / 4, mode)
    above = light - ground
    grain = 2 * np.median(above[above < 30])
    yellow = (image[..., 0] + image[..., 1]) / 2 - image[..., 2]
    yellow = yellow - np.median(yellow)
    amount = np.maximum(smoothstep(0, 1, (light - ground - grain) / 55), smoothstep(18, 45, yellow))
    # Einzelne helle Körner sind keine Markierung: nur Flecken ab einigen Pixeln, zusammenhängend auch über die Kante
    seed = amount > 0.45
    wide = np.pad(seed, [(8, 8) if m == 'wrap' else (0, 0) for m in mode], mode='wrap')
    labels, count = nd.label(wide, np.ones((3, 3)))
    if count:
        boxes = nd.find_objects(labels)
        keep = [False] + [max(b[0].stop - b[0].start, b[1].stop - b[1].start) >= 7 for b in boxes]
        wide = np.array(keep)[labels]
    cut = [slice(8, -8) if m == 'wrap' else slice(None) for m in mode]
    near = nd.binary_dilation(wide[tuple(cut)], np.ones((3, 3)))
    amount = amount * near

    # Breite helle Streifen über die ganze Länge sind Gleisbett oder Beton, keine Farbe
    share = image.shape[1] / 128
    strip = np.median(amount, 0) > 0.25
    strip = nd.binary_closing(np.pad(strip, 20), np.ones(int(2.5 * share) | 1))[20:-20]
    labels, count = nd.label(strip)
    for index in range(1, count + 1):
        columns = np.flatnonzero(labels == index)
        if len(columns) > 15 * share:
            amount[:, max(columns[0] - 1, 0):columns[-1] + 2] = 0
    return amount


def straighten(paint, factor, mode):
    """Vergrößert die Markierung und glättet sie entlang ihrer eigenen Kante: aus Treppen werden gerade Linien."""
    share = paint.shape[1] / 128
    smooth = blur(paint, 0.7 * share, mode)
    dy, dx = (nd.sobel(smooth, axis=a, mode=mode) for a in (0, 1))
    xx, yy, xy = (blur(v, 1.8 * share, mode) for v in (dx * dx, dy * dy, dx * dy))
    both = np.hypot(xx - yy, 2 * xy)
    steady = enlarge(both / (xx + yy + 1e-4), factor, mode).clip(0, 1)
    angle = 0.5 * np.arctan2(enlarge(2 * xy, factor, mode), enlarge(xx - yy, factor, mode)) + np.pi / 2
    big = enlarge(blur(paint, 0.4 * share ** 1.5, mode), factor, mode)
    y, x = np.indices(big.shape, float)
    reach = 2.2 * share * factor * steady ** 2
    total, weights = 0, 0
    for step in np.linspace(-2, 2, 13):
        weight = np.exp(-step * step / 2)
        at = [y + np.sin(angle) * step * reach, x + np.cos(angle) * step * reach]
        at = [np.mod(a, n) if m == 'wrap' else a for a, n, m in zip(at, big.shape, mode)]
        total = total + weight * nd.map_coordinates(big, at, order=1, mode='nearest')
        weights += weight
    return total / weights


def runs(mask, axis):
    """Länge des durchgehenden Stücks, in dem jeder gesetzte Pixel entlang der Achse liegt."""
    m = np.moveaxis(mask, axis, 0).astype(int)
    before, after = np.zeros_like(m), np.zeros_like(m)
    for i in range(len(m)):
        before[i] = m[i] * ((before[i - 1] if i else 0) + 1)
        after[-1 - i] = m[-1 - i] * ((after[-i] if i else 0) + 1)
    return np.moveaxis((before + after - 1).clip(0), 0, axis)


def strokes(paint, factor, mode):
    """Ausgefranste und unterbrochene Striche, die für sich stehen: ein Rechteck, überall gleich breit. Liefert wie bars."""
    share = paint.shape[1] / 128
    result = np.zeros([n * factor for n in paint.shape])
    rest = paint.copy()
    long = int(5 * share) | 1
    for turned in (False, True):
        cover = (paint.T if turned else paint)
        target, left = (result.T, rest.T) if turned else (result, rest)
        size = cover.shape[0]
        lead = size if mode[1 if turned else 0] == 'wrap' else 0 # ein Strich läuft über die Kachelkante weiter
        cover = np.pad(cover, ((lead, lead), (0, 0)), mode='wrap')
        # Lücken nur entlang des Strichs schließen, sonst wachsen Nachbarn zusammen
        mask = np.pad(cover > 0.4, long, mode='edge')
        mask = nd.binary_closing(mask, np.ones((long, 1)))[long:-long, long:-long]
        across = runs(mask, 1)
        own = mask & (runs(mask, 0) >= 3 * across)
        alone = own
        # Wo ein anderer Strich abzweigt, geht dieser weiter
        own = mask & nd.binary_closing(np.pad(own, long, mode='edge'), np.ones((long, 1)))[long:-long, long:-long]
        labels, _ = nd.label(own, np.ones((3, 3)))
        pieces, count = nd.label(mask & ~own) # Fransen zählen nicht als Nachbarn
        others = (np.bincount(pieces.ravel(), minlength=count + 1) > 60 * share * share)[pieces] & mask & ~own
        for index, box in enumerate(nd.find_objects(labels), 1):
            length = box[0].stop - box[0].start
            if lead and (box[0].start == 0) != (box[0].stop == cover.shape[0]): # am Rand der Wiederholung abgeschnitten
                continue
            x0, x1 = max(box[1].start - 1, 0), min(box[1].stop + 1, cover.shape[1])
            line = cover[box[0], x0:x1]
            total = line.sum(1)
            filled = total > 0.4
            if length < 12 * share or filled.mean() < 0.6 or box[1].start == 0 or box[1].stop == cover.shape[1]:
                continue
            width = np.median(total[filled])
            if length < 4 * width or box[1].stop - box[1].start > 1.7 * width + 3 * share or width > 14 * share:
                continue
            if total.min() > 0.5 * width and total.std() < 0.12 * width: # sauber, das kann bars genauer
                continue
            # Teile größerer Zeichen (Zebrastreifen, Pfeilspitzen) bleiben bei ihnen
            around = (slice(max(box[0].start - 1, 0), box[0].stop + 1), slice(x0, x1))
            part = labels[around] == index
            if (nd.binary_dilation(part, np.ones((3, 3))) & others[around] & ~part).sum() > (0.15 if width < 6 * share else 0.8) * length:
                continue
            # Randlinie neben einem Zebrastreifen: zwei Breiten in einem Strich
            steps = nd.median_filter(total, int(12 * share) | 1)[filled]
            ends = int(4 * share) # dort läuft die Farbe oft nur aus
            steps = steps[ends:-ends] if len(steps) > 4 * ends else steps
            if width < 6 * share and np.percentile(steps, 90) > 1.7 * np.percentile(steps, 10) + 1.5 * share:
                continue
            centre = (line * (np.arange(x0, x1) + 0.5)).sum(1) / np.maximum(total, 1e-3)
            # Rand anderer Zeichen (Zickzack): dort wandert die Mitte
            if np.abs(centre - np.median(centre[filled]))[filled].mean() > 0.35 * width + 0.5 * share:
                continue
            middle = np.average(centre[filled], weights=total[filled])
            width = max(width, 1.2 * share)
            x = (np.arange(target.shape[1]) + 0.5) / factor
            inside = np.clip((x - middle + width / 2) * factor + 0.5, 0, 1) * np.clip((middle + width / 2 - x) * factor + 0.5, 0, 1)
            # An einem querenden Strich ohne Spalt anschließen
            reach = int(3.5 * share)
            crossing = np.flatnonzero(across[box].max(1) > max(3 * width, 12 * share))
            columns = slice(box[1].start, box[1].stop)
            free = np.flatnonzero((alone[box] & (labels[box] == index)).any(1))
            start, stop = box[0].start + free[0], box[0].start + free[-1] + 1
            for at in crossing if width < 6 * share else (): # nicht über den querenden Strich hinaus
                if at < min(16 * share, length / 2):
                    start = max(start, box[0].start + at)
                elif at > max(length - 16 * share, length / 2):
                    stop = min(stop, box[0].start + at)
            start -= reach if others[max(start - reach, 0):start, columns].any() else 0
            stop += reach if others[stop:stop + reach, columns].any() else 0
            rows = np.arange(start * factor, stop * factor) - lead * factor
            clear = np.arange(box[0].start - 2, box[0].stop + 2) - lead
            if lead:
                rows, clear = rows % (size * factor), clear % size
            rows, clear = np.unique(rows[(rows >= 0) & (rows < size * factor)]), np.unique(clear[(clear >= 0) & (clear < size)])
            target[rows] = np.maximum(target[rows], inside)
            left[clear, x0:x1] = 0
    return result, rest


def bars(paint, factor):
    """Gerade Striche längs und quer als Rechtecke mit eckigen Enden. Liefert sie vergrößert und was übrig bleibt."""
    share = paint.shape[1] / 128
    size = max(1, int(2 * share) - 1) | 1
    mask = np.pad(paint > 0.4, 8, mode='edge')
    mask = nd.binary_closing(mask, np.ones((size, size)))[8:-8, 8:-8]
    down, across = runs(mask, 0), runs(mask, 1)
    # Schräges (Pfeile, Zickzack) zerfiele in Stücke: nur, was als Ganzes aus geraden Strichen besteht
    labels, count = nd.label(mask, np.ones((3, 3)))
    if count:
        plain = nd.mean(np.maximum(down, across) >= 1.6 * np.minimum(down, across), labels, np.arange(count + 1))
        mask = mask & (np.nan_to_num(plain) > 0.85)[labels]
    result = np.zeros([n * factor for n in paint.shape])
    rest = paint.copy()
    for turned in (False, True):
        cover = (paint.T if turned else paint)
        own = (across >= 1.6 * down).T if turned else down >= 1.6 * across
        own = own & (mask.T if turned else mask)
        # Ein Korn neben dem Strich trennt ihn nicht
        gap = int(4 * share) | 1
        thin = nd.binary_closing(np.pad(own, gap), np.ones((gap, 1)))[gap:-gap, gap:-gap] & (cover > 0.4)
        labels, _ = nd.label(own | thin, np.ones((3, 3)))
        target = result.T if turned else result
        left = rest.T if turned else rest
        for index, box in enumerate(nd.find_objects(labels), 1):
            part = labels[box] == index
            length, thick = part.shape
            filled = part.any(1)
            width = np.median(part[filled].sum(1))
            if length < max(5, 1.6 * width) or thick > 1.7 * width + 2 or filled.mean() < 0.8:
                continue
            x0, x1 = max(box[1].start - 1, 0), min(box[1].stop + 1, cover.shape[1])
            line = cover[box[0], x0:x1]
            total = line.sum(1)
            place = np.arange(x0, x1) + 0.5
            centre = (line * place).sum(1) / np.maximum(total, 1e-3)
            strong = nd.maximum_filter1d(line.max(1), 3)
            total = total / np.maximum(strong, 0.3)
            whole = length == cover.shape[0]
            good = strong > 0.4
            if good.sum() < 3:
                continue
            row = np.arange(length)
            # Wo die Breite springt (Randlinie neben einem Zebrastreifen), beginnt ein neues Stück
            wide = nd.median_filter(total, 5) > 1.7 * np.percentile(total[good], 20)
            cuts = np.r_[0, np.flatnonzero(np.diff(wide.astype(int))) + 1, length]

            def smooth(v):
                v = np.interp(row, row[good], v[good])
                if len(cuts) == 2:
                    return nd.gaussian_filter1d(v, 14 * share, mode='wrap' if whole else 'nearest')
                return np.concatenate([nd.gaussian_filter1d(v[a:b], 9 * share, mode='nearest') for a, b in zip(cuts, cuts[1:])])

            fine = (np.arange(length * factor) + 0.5) / factor - 0.5
            near = np.arange(length * factor) // factor
            centre, total = ((smooth(v)[near] if len(cuts) > 2 else np.interp(fine, row, smooth(v))) for v in (centre, total))
            strong = np.interp(fine, row, nd.gaussian_filter1d(strong, 1.5 * share, mode='wrap' if whole else 'nearest'))
            # Was am Bildrand anliegt, bleibt am Bildrand
            low = np.full_like(centre, -9) if box[1].start == 0 else centre - total / 2
            high = np.full_like(centre, 1e6) if box[1].stop == cover.shape[1] else centre + total / 2
            x = (np.arange(target.shape[1]) + 0.5) / factor
            inside = np.clip((x - low[:, None]) * factor + 0.5, 0, 1) * np.clip((high[:, None] - x) * factor + 0.5, 0, 1)
            rows = slice(box[0].start * factor, box[0].stop * factor)
            target[rows] = np.maximum(target[rows], inside * smoothstep(0.1, 0.8, strong)[:, None])
            left[max(box[0].start - 1, 0):box[0].stop + 1, x0:x1] = 0
    return result, rest


def paving(shape):
    """Kleinpflaster: Reihen quer zur Fahrt, versetzt. Liefert Helligkeit (Stufen) und Anteil der Fuge."""
    rows, columns = round(shape[0] / 7), round(shape[1] / 10)
    rng = np.random.default_rng(11)
    y, x = np.indices(shape, float)
    y = y / shape[0] * rows + 0.10 * noise(shape, 9, 12)
    x = x / shape[1] * columns + 0.10 * noise(shape, 9, 13)
    row = np.floor(y).astype(int) % rows
    x = x + rng.uniform(0, 1, rows)[row]
    column = np.floor(x).astype(int) % columns
    edge = np.minimum(np.minimum(x % 1, 1 - x % 1) * 10, np.minimum(y % 1, 1 - y % 1) * 7)
    joint = 1 - smoothstep(0.2, 1.5, edge)
    return rng.standard_normal((rows, columns))[row, column] * 4.5, joint


def fill(image, weight, sigma, mode):
    """Weichgezeichnet, aber nur aus den Pixeln mit Gewicht."""
    base = blur(weight, sigma, mode)
    far = blur(weight, sigma * 5, mode)
    mean = (image * weight[..., None]).sum((0, 1)) / max(weight.sum(), 1e-6)
    a = blur(image * weight[..., None], sigma, mode)
    b = blur(image * weight[..., None], sigma * 5, mode)
    b = (b + mean * 1e-3) / (far[..., None] + 1e-3)
    return (a + b * 0.05) / (base[..., None] + 0.05)


def shape(points, size, factor):
    """Eine Form aus --marks, vergrößert, mit glatter Kante. size: Höhe und Breite des Originals."""
    if not isinstance(points[0], list):
        x0, y0, x1, y1 = points
        points = [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]
    fine = 4
    canvas = Image.new('L', (size[1] * factor * fine, size[0] * factor * fine))
    ImageDraw.Draw(canvas).polygon([(x * factor * fine - 0.5, y * factor * fine - 0.5) for x, y in points], fill=255)
    return np.asarray(canvas.resize((size[1] * factor, size[0] * factor), Image.Resampling.BOX), float) / 255


def road(image, width, strength, paved=False, marks=None):
    mode = modes(image)
    factor = width // image.shape[1]
    paint = paintOf(image, mode)
    if marks: # was sonst hell ist (Schienen, Beton), gehört zum Boden
        known = np.max([shape(points, image.shape[:2], 1) for points in marks], 0) > 0
        paint = paint * nd.binary_dilation(known, np.ones((5, 5)))
    ground = 1 - smoothstep(0.02, 0.25, nd.grey_dilation(paint, size=(3, 3), mode=mode))

    # Längs durchgehende Dinge (Fugen, Schienen, Fahrspuren) bleiben scharf, der Rest wird vom Rauschen befreit
    total = ground.sum(0)
    column = (image * ground[..., None]).sum(0) / np.maximum(total, 1e-6)[:, None]
    known = total > image.shape[0] * 0.2
    if known.any():
        for c in range(3):
            column[:, c] = np.interp(np.arange(len(column)), np.flatnonzero(known), column[known, c])
    # Schwache Streifen im Mittel sind nur Reste des Rauschens
    even = nd.gaussian_filter1d(column, 2.0 * image.shape[1] / 128, axis=0, mode=mode[1])
    detail = np.abs((column - even) @ LUMA)[:, None]
    column = even + (column - even) * smoothstep(3, 8, nd.maximum_filter1d(detail, 3, axis=0))
    column = np.broadcast_to(column, image.shape)
    soft = column + fill(image - column, ground, 2.0 * image.shape[1] / 128, mode)
    # Das Spiel setzt Straßenteile mitten in der Textur aneinander. Schwache Streifen und Flecken geben dort eine Kante,
    # sobald kein grobes Rauschen sie verdeckt: übrig bleiben nur deutliche (Fahrspuren, Fugen, Gleise).
    middle = np.median(soft[ground > 0.5], 0) if (ground > 0.5).any() else np.median(soft, (0, 1))
    away = np.abs((soft - middle) @ LUMA)
    away = blur(away, 1.5 * image.shape[1] / 128, mode)
    soft = middle + (soft - middle) * (0.12 + 0.88 * smoothstep(5, 13, away))[..., None]
    below = enlarge(soft, factor, mode)

    grain = asphalt(below.shape[:2])
    tone = (below @ LUMA)[..., None]
    result = below + (grain * strength)[..., None] * np.clip(tone / 100, 0.35, 1.2)
    result += (noise(grain.shape, 14, 5) * 1.2)[..., None]

    if paved:
        stone, joint = paving(grain.shape)
        result += (stone * (1 - joint))[..., None] + joint[..., None] * np.array([-13.0, -13.0, -21.0])

    if marks:
        worn = smoothstep(0.8, 2.6, 0.9 * noise(grain.shape, 0.9, 7) + 0.5 * noise(grain.shape, 12, 8))
        for points in marks:
            cover = shape(points, image.shape[:2], factor)
            own = np.clip(paint, 0, 1) ** 3 * (shape(points, image.shape[:2], 1) > 0.9)
            own = own if own.any() else np.clip(paint, 0, 1) ** 3
            colour = enlarge(fill(image, own, 1.0, mode), factor, mode) # nur aus dieser Form, Nachbarn färben nicht ab
            cover = (cover * (1 - 0.4 * worn))[..., None]
            result = result * (1 - cover) + (colour + (grain * strength * 0.5)[..., None]) * cover
    elif paint.max() > 0.4:
        colour = enlarge(fill(image, np.clip(paint, 0, 1) ** 3, 1.0, mode), factor, mode)
        peak = blur(nd.grey_dilation(paint, size=(5, 5), mode=mode), image.shape[1] / 128, mode)
        peak = enlarge(peak, factor, mode)
        first, rest = strokes(paint, factor, mode)
        straight, rest = bars(rest, factor)
        straight = np.maximum(straight, first)
        amount = straighten(rest, factor, mode)
        cover = amount / np.maximum(peak, 0.3)
        # Abnutzung: in den Poren scheint der Asphalt durch
        cover = smoothstep(0.38, 0.54, cover + 0.012 * noise(grain.shape, 1.5, 6))
        # Fast weggefahrene Farbe bleibt ein Schleier und zerfällt nicht in Stücke
        fresh = smoothstep(0.45, 0.85, peak)
        cover = cover * fresh + smoothstep(0.05, 1.0, amount) * (1 - fresh)
        cover = np.maximum(cover, straight)
        worn = smoothstep(0.8, 2.6, 0.9 * noise(grain.shape, 0.9, 7) + 0.5 * noise(grain.shape, 12, 8))
        cover = (cover * (1 - 0.4 * worn))[..., None]
        result = result * (1 - cover) + (colour + (grain * strength * 0.5)[..., None]) * cover
    return np.clip(result, 0, 255)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source')
    parser.add_argument('target')
    parser.add_argument('--only', help='JSON-Liste mit Dateinamen')
    parser.add_argument('--width', type=int, default=1024)
    parser.add_argument('--paving', help='JSON-Liste der Bilder, die Kleinpflaster zeigen')
    parser.add_argument('--marks', help='JSON: je Bild die Formen aller Markierungen')
    parser.add_argument('--grain', type=float, default=7.0, help='Streuung der Körnung in Stufen von 255')
    args = parser.parse_args()
    names = json.load(open(args.only)) if args.only else sorted(os.listdir(args.source))
    paved = set(json.load(open(args.paving))) if args.paving else set()
    marks = json.load(open(args.marks)) if args.marks else {}
    os.makedirs(args.target, exist_ok=True)
    for name in names:
        source = Image.open(os.path.join(args.source, name)).convert('RGBA')
        pixels = np.asarray(source, float)
        if pixels[..., 3].min() < pixels[..., 3].max():
            print('Transparenz, ausgelassen:', name)
            continue
        built = road(pixels[..., :3], args.width, args.grain, name in paved, marks.get(name)).round().astype('uint8')
        out = Image.fromarray(built).convert('RGBA')
        out.putalpha(int(pixels[0, 0, 3]))
        out.save(os.path.join(args.target, name))


if __name__ == '__main__':
    main()
