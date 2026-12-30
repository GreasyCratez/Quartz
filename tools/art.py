"""Quartz artwork that is not part of the rendered panel, drawn from code (Pillow): the printed algorithms, the LCD's characters,
the lamps, everything on the monitor (windows, operator boxes and their routing, envelope columns, bars, flat keys), the
small wave pictures, the cover over rack-only controls, the tile art. The routing table is the engine's own.
"""
import math
from functools import lru_cache
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

import dots
import panel_geom as G

HERE = Path(__file__).resolve().parent
DOT, PAPER = G.DOT + (255,), G.PAPER + (255,)
# who modulates whom (bit 0 = operator 1) and which operators are heard: src/qz_engine.h kMods, kCarriers
MODS = [(2, 4, 8, 0), (2, 12, 0, 0), (10, 4, 0, 0), (6, 0, 8, 0), (2, 0, 8, 0), (8, 8, 8, 0), (0, 0, 8, 0), (0, 0, 0, 0)]
CARRIERS = [1, 1, 1, 1, 5, 7, 7, 15]
METER = 12


@lru_cache(None)
def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(str(HERE / "fonts" / name), int(size))


def strip(frames):
    w, h = frames[0].size
    im = Image.new("RGBA", (w, h * len(frames)))
    for i, f in enumerate(frames):
        im.paste(f, (0, i * h))
    return im


def canvas(size, s=3):
    im = Image.new("RGBA", (size[0] * s, size[1] * s))
    return im, ImageDraw.Draw(im), s


def small(im, size):
    return im.resize(size, Image.LANCZOS)


# ---- the algorithms printed on the panel ------------------------------------------------------------------------------------
# operator 1..4: (steps left of the output, row)
SEATS = [((0, 0), (1, 0), (2, 0), (3, 0)), ((0, .5), (1, .5), (2, 0), (2, 1)), ((0, .5), (1, 0), (2, 0), (1, 1)), ((0, .5), (1, 0), (1, 1), (2, 1)),
         ((0, 0), (1, 0), (0, 1), (1, 1)), ((0, 0), (0, 1), (0, 2), (1, 1)), ((0, 0), (0, 1), (0, 2), (1, 2)), ((0, 0), (0, 1), (0, 2), (0, 3))]


def algorithm(d, s, ox, oy, size, a, line, soft):
    """One cell of the chart: modulators left, what is heard right, operator 4 with its feedback loop."""
    w, h = size
    seats = SEATS[a]
    rows = max(r for _, r in seats) + 1
    top = 14 + (4 - rows) * 21 / 2.0
    box = {o: (w - 31 - 20.5 * c, top + 21 * r) for o, (c, r) in zip(range(1, 5), seats)}
    k = 17

    def ln(pts, col=line, wd=1.5):
        d.line([((ox + x) * s, (oy + y) * s) for x, y in pts], fill=col, width=int(wd * s), joint="curve")
    for t in range(1, 5):
        for m in range(1, 5):
            if MODS[a][t - 1] >> (m - 1) & 1:
                (x0, y0), (x1, y1) = box[m], box[t]
                mid = x1 - 2.5
                ln([(x0 + k, y0 + k / 2), (mid, y0 + k / 2), (mid, y1 + k / 2), (x1, y1 + k / 2)])
    heard = [o for o in range(1, 5) if CARRIERS[a] >> (o - 1) & 1]
    bus = w - 8
    for o in heard:
        ln([(box[o][0] + k, box[o][1] + k / 2), (bus, box[o][1] + k / 2)])
    if len(heard) > 1:
        ln([(bus, box[heard[0]][1] + k / 2), (bus, box[heard[-1]][1] + k / 2)])
    x, y = box[4]
    ln([(x, y + 12), (x - 4, y + 12), (x - 4, y - 4), (x + 9, y - 4), (x + 9, y)], soft)
    for o, (x, y) in box.items():
        d.rectangle([(ox + x) * s, (oy + y) * s, (ox + x + k) * s, (oy + y + k) * s], outline=line, width=int(1.5 * s))
        d.text(((ox + x + k / 2 + .3) * s, (oy + y + k / 2) * s), str(o), font=font(16 * s), fill=line, anchor="mm")
    d.text(((ox + 10) * s, (oy + h - 14) * s), str(a + 1), font=font(22 * s), fill=line, anchor="lm")


def algorithm_lit(under, a):
    im, d, s = canvas(under.size)
    w, h = under.size
    d.rounded_rectangle([2 * s, 2 * s, (w - 2) * s - 1, (h - 2) * s - 1], 4 * s, fill=(20, 62, 52, 255), outline=G.JADE_LIT + (255,), width=2 * s)
    algorithm(d, s, 0, 0, (w, h), a, (206, 255, 236, 255), G.JADE_LIT + (255,))
    out = under.convert("RGBA")
    out.alpha_composite(small(im, under.size))
    return out


# ---- LCD and lamps ------------------------------------------------------------------------------------------------------------
def lcd_chars():
    frames = []
    for code in range(32, 127):
        im = Image.new("RGBA", G.LCD_CELL)
        dots.char(ImageDraw.Draw(im), 1, 0, code, G.LCD_INK + (235,), 3)
        frames.append(im)
    return strip(frames)


def lcd_ground(bg):
    """the unlit cells, faintly there as on the real thing, and the red lamp"""
    cells = Image.new("RGBA", bg.size)
    d = ImageDraw.Draw(cells)
    for n in range(16):
        x = G.LCD_AT[0] + G.LCD_CELL[0] * n
        d.rectangle([x + 1, G.LCD_AT[1], x + 15, G.LCD_AT[1] + 23], fill=G.LCD_INK + (15,))
    bg.alpha_composite(cells)
    d = ImageDraw.Draw(bg)
    x, y = G.LAMP
    halo = Image.new("RGBA", bg.size)
    ImageDraw.Draw(halo).rectangle([x - 10, y - 4, x + 10, y + 4], fill=G.LED + (150,))
    bg.alpha_composite(halo.filter(ImageFilter.GaussianBlur(5)))
    d.rectangle([x - 9, y - 3, x + 9, y + 3], fill=G.LED + (255,))
    d.rectangle([x - 6, y - 2, x + 6, y - 1], fill=(255, 178, 160, 255))


def lamp_bar():
    """an operator's level in red light"""
    w, h = 90, 12
    frames = []
    for f in range(METER + 1):
        im, d, s = canvas((w, h))
        for k in range(METER):
            on = k < f
            d.rectangle([(1 + 7.4 * k) * s, 2 * s, (6.6 + 7.4 * k) * s, 10 * s], fill=(G.LED if on else (58, 20, 18)) + (255,))
        frames.append(small(im, (w, h)))
    return strip(frames)


# ---- the monitor --------------------------------------------------------------------------------------------------------------
def screen(bg, box):
    """A lit black and white picture: paper with a breath of scan lines and darker corners."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    im = Image.new("RGBA", (w, h), PAPER)
    lines = Image.new("RGBA", (w, h))
    for y in range(0, h, 2):
        ImageDraw.Draw(lines).line([(0, y), (w, y)], fill=(0, 0, 0, 9))
    im.alpha_composite(lines)
    edge = Image.new("L", (w, h), 60)
    ImageDraw.Draw(edge).rounded_rectangle([10, 10, w - 11, h - 11], 30, fill=0)
    dark = Image.new("RGBA", (w, h), (10, 16, 18, 255))
    dark.putalpha(edge.filter(ImageFilter.GaussianBlur(14)))
    im.alpha_composite(dark)
    mask = Image.new("L", (w * 3, h * 3))
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w * 3 - 1, h * 3 - 1], 24, fill=255)
    bg.paste(im, (x0, y0), mask.resize((w, h), Image.LANCZOS))


def window(im, box, title, close=True):
    """A desktop window: double border, a title bar of lines, a close box."""
    x0, y0, x1, y1 = box
    d = ImageDraw.Draw(im)
    d.rectangle([x0 + 4, y0 + 4, x1 + 1, y1 + 1], fill=DOT)
    d.rectangle([x0, y0, x1 - 2, y1 - 2], fill=PAPER, outline=DOT, width=2)
    t = y0 + G.TITLE_H
    d.rectangle([x0, t, x1 - 2, t + 1], fill=DOT)
    left = x0 + 2
    if close:
        d.rectangle([x0 + 32, y0, x0 + 33, t], fill=DOT)
        d.rectangle([x0 + 9, y0 + 9, x0 + 24, y0 + 24], outline=DOT, width=2)
        left = x0 + 34
    for y in range(y0 + 6, t - 3, 4):
        d.rectangle([left + 5, y, x1 - 8, y + 1], fill=DOT)
    if title:
        caption(im, box, title)


def caption(im, box, title):
    x0, y0, x1, _ = box
    m = (x0 + 34 + x1) // 2
    w = dots.width(title)
    d = ImageDraw.Draw(im)
    d.rectangle([m - w // 2 - 9, y0 + 3, m + w // 2 + 9, y0 + G.TITLE_H - 2], fill=PAPER)
    dots.text(d, m, y0 + 7, title, DOT, 3, "m")


def titles(box, words):
    """a window's live title: one picture a choice, only as large as the longest"""
    w = max(dots.width(t) for t in words) + 20
    out = []
    for t in words:
        im = Image.new("RGBA", (w, G.TITLE_H - 5), PAPER)
        dots.text(ImageDraw.Draw(im), w / 2.0, 4, t, DOT, 3, "m")
        out.append(im)
    return strip(out), ((box[0] + 34 + box[2]) // 2 - w // 2, box[1] + 3)


def flat(size, label, on, thick=2):
    im = Image.new("RGBA", size, DOT if on else PAPER)
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, size[0] - 1, size[1] - 1], outline=DOT, width=thick)
    if label:
        dots.text(d, size[0] / 2.0, (size[1] - 21) // 2, label, PAPER if on else DOT, 3, "m")
    return im


def routing(alg):
    """The lines between the four boxes; thick where one operator bends another, double where it is heard."""
    x0, y0, x1, y1 = G.SCREEN
    im = Image.new("RGBA", (x1 - x0, y1 - y0))
    d = ImageDraw.Draw(im)

    def path(pts, width=4):
        h = width // 2
        for (ax, ay), (bx, by) in zip(pts, pts[1:]):
            d.rectangle([min(ax, bx) - x0 - h, min(ay, by) - y0 - h, max(ax, bx) - x0 + h - 1, max(ay, by) - y0 + h - 1], fill=DOT)

    def arrow(x, y, dx, dy):
        for k in range(7):                                              # stepped, like everything on that screen
            a, b = x - x0 - dx * 2 * k, y - y0 - dy * 2 * k
            d.rectangle([a - (k * 2 if dy else 1), b - (k * 2 if dx else 1), a + (k * 2 if dy else 0), b + (k * 2 if dx else 0)], fill=DOT)
    mid = {o: (G.tile(o)[1] + G.tile(o)[3]) // 2 for o in range(1, 5)}
    left, right = G.TILE_X, G.TILE_X + G.TILE_W
    lane = {4: 96, 3: 128}
    for m in range(2, 5):
        targets = [t for t in range(1, m) if MODS[alg][t - 1] >> (m - 1) & 1]
        if m - 1 in targets:
            cx = left + G.TILE_W // 2
            path([(cx, G.tile(m)[3]), (cx, G.tile(m - 1)[1] - 4)], 6)
            arrow(cx, G.tile(m - 1)[1] - 3, 0, 1)
        far = [t for t in targets if t < m - 1]
        if far:
            x = lane[m]
            path([(left, mid[m] + 12), (x, mid[m] + 12), (x, mid[min(far)] - 12 + 8 * (m == 3))])
            for t in far:
                yy = mid[t] - 12 + 8 * (m == 3)
                path([(x, yy), (left - 4, yy)])
                arrow(left - 3, yy, 1, 0)
    heard = [o for o in range(1, 5) if CARRIERS[alg] >> (o - 1) & 1]
    for o in heard:
        path([(right, mid[o]), (G.BUS_X, mid[o])])
    path([(G.BUS_X, mid[max(heard)]), (G.BUS_X, G.OUT_Y)])
    arrow(G.BUS_X, G.OUT_Y + 8, 0, 1)
    dots.text(d, G.BUS_X - 18 - x0, G.OUT_Y - 8 - y0, "OUT", DOT, 3, "r")
    ty = G.tile(4)[1]
    path([(right, mid[4] - 20), (right + 26, mid[4] - 20), (right + 26, ty - 16), (left + 112, ty - 16), (left + 112, ty - 4)])
    arrow(left + 112, ty - 3, 0, 1)
    dots.text(d, right + 40 - x0, ty - 22 - y0, "FB", DOT, 3)
    return im


def routings():
    return strip([routing(a) for a in range(8)])


def operator_box(op):
    """METER + 1 pictures: the box fills with dither as the operator sounds."""
    w, h = G.TILE_W, G.TILE_H
    shade = dots.dither((w, h), DOT)
    out = []
    for f in range(METER + 1):
        im = Image.new("RGBA", (w, h), PAPER)
        x = 54 + (w - 58) * f // METER
        if f:
            im.paste(shade.crop((54, 4, x, h - 4)), (54, 4), shade.crop((54, 4, x, h - 4)))
            ImageDraw.Draw(im).rectangle([x - 3, 4, x, h - 5], fill=DOT)
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, w - 1, h - 1], outline=DOT, width=3)
        d.rectangle([51, 0, 53, h - 1], fill=DOT)
        dots.char(d, 14, (h - 35) // 2, ord(str(op)), DOT, 5)
        out.append(im)
    return strip(out)


RING_BOX = (G.TILE_X - 10, G.TILE_Y[3] - 10, G.TILE_X + G.TILE_W + 10, G.TILE_Y[0] + G.TILE_H + 10)


def rings():
    """Four pictures: the frame and handles of a selected object."""
    x0, y0, x1, y1 = RING_BOX
    out = []
    for op in range(1, 5):
        im = Image.new("RGBA", (x1 - x0, y1 - y0))
        d = ImageDraw.Draw(im)
        a, b, c, e = [v - o for v, o in zip(G.tile(op), (x0, y0, x0, y0))]
        d.rectangle([a - 3, b - 3, c + 2, e + 2], outline=DOT, width=6)
        d.rectangle([a, b, a + 53, e - 1], fill=DOT)
        dots.char(d, a + 14, b + (G.TILE_H - 35) // 2, ord(str(op)), PAPER, 5)
        for hx in (a, c):
            for hy in (b, e):
                d.rectangle([hx - 9, hy - 9, hx + 8, hy + 8], fill=PAPER)
                d.rectangle([hx - 7, hy - 7, hx + 6, hy + 6], fill=DOT)
        out.append(im)
    return strip(out)


def column(w, step):
    """41 pictures of one column of an envelope: a black top edge over dither."""
    h = 40 * step
    shade = dots.dither((w, h), DOT)
    out = []
    for f in range(41):
        im = Image.new("RGBA", (w, h))
        y = h - f * step
        if f:
            im.paste(shade.crop((0, y, w, h)), (0, y))
        ImageDraw.Draw(im).rectangle([0, min(y, h - 5), w - 1, min(y, h - 5) + 4], fill=DOT)
        out.append(im)
    return strip(out)


def graph_ground(im, x, y, w, step, words=True):
    """dotted level lines, a dashed line where the key is let go, the floor"""
    d = ImageDraw.Draw(im)
    h = 40 * step
    for part in range(0, 4):
        for a in range(x, x + 32 * w, 12):
            d.rectangle([a, y + h * part // 4, a + 1, y + h * part // 4 + 1], fill=DOT)
    off = x + 24 * w
    for b in range(y, y + h, 10):
        d.rectangle([off - 1, b, off, b + 5], fill=DOT)
    d.rectangle([x - 2, y + h, x + 32 * w + 1, y + h + 2], fill=DOT)
    if words:
        dots.text(d, x, y + h + 16, "KEY ON", DOT)
        dots.text(d, x + 32 * w, y + h + 16, "KEY OFF", DOT, 3, "r")
        d.rectangle([off - 1, y + h, off, y + h + 11], fill=DOT)


def bar(w, h=18, frames=64):
    """A scroll bar as the desktop drew it, filled with dither up to a white thumb."""
    out = []
    shade = dots.dither((w, h), DOT)
    for f in range(frames):
        im = Image.new("RGBA", (w, h), PAPER)
        x = int((w - 24) * f / (frames - 1.0))
        im.paste(shade.crop((0, 0, x + 4, h)), (0, 0), shade.crop((0, 0, x + 4, h)))
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, w - 1, h - 1], outline=DOT, width=2)
        d.rectangle([x, 0, x + 23, h - 1], fill=PAPER, outline=DOT, width=3)
        out.append(im)
    return strip(out)


# ---- wave pictures -----------------------------------------------------------------------------------------------------------
def curve(ys, size, colour):
    s = 4
    w, h = size
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    n, pad = len(ys), 3 * s
    d.line([(pad, h * s / 2), (w * s - pad, h * s / 2)], fill=colour + (60,), width=s)
    pts = [(pad + i * (w * s - 2 * pad) / (n - 1.0), h * s / 2 - y * (h * s / 2 - pad)) for i, y in enumerate(ys)]
    d.line(pts, fill=colour + (255,), width=int(2.4 * s), joint="curve")
    return im.resize(size, Image.LANCZOS)


def icons(kind, size, colour=G.LCD_INK):
    m = 96
    t = [i / float(m) for i in range(m + 1)]
    sin = lambda p: math.sin(2 * math.pi * p)
    two = lambda p: math.sin(4 * math.pi * p)
    if kind == "lwave":
        shapes = [[2 * p - 1 for p in t[:-1]] + [-1], [1 if p < 0.5 else -1 for p in t], [4 * p if p < 0.25 else 2 - 4 * p if p < 0.75 else 4 * p - 4 for p in t]]
        held = [0.3, -0.7, 0.9, -0.2, 0.6, -0.9]
        shapes.append([held[min(5, int(p * 6))] for p in t])
    else:
        half = lambda f: (lambda p: f(p) if p < 0.5 else 0.0)
        shapes = [[g(p) for p in t] for g in (
            sin, lambda p: sin(p) * abs(sin(p)), half(sin), half(lambda p: sin(p) ** 2), half(two), half(lambda p: two(p) * abs(two(p))),
            half(lambda p: abs(two(p))), half(lambda p: two(p) ** 2))]
    return strip([curve(ys, size, colour) for ys in shapes])


def veil(size):
    """Over a control the compact model does not have: the knob and its read-out are covered, the name stays readable."""
    im, d, s = canvas(size)
    w, h = size
    col = G.VEIL + (255,)
    d.rounded_rectangle([0, 8 * s, 86 * s, h * s - 1], radius=40 * s, fill=col)
    d.rounded_rectangle([84 * s, 34 * s, w * s - 1, h * s - 8 * s], radius=8 * s, fill=col)
    d.text(((84 + w) * s / 2.0, (34 + h - 8) * s / 2.0), "RACK ONLY", font=font(22 * s), fill=G.SOFT + (255,), anchor="mm")
    return small(im, size)


# ---- the Sounds mode tile --------------------------------------------------------------------------------------------------
def tile_art(w=810, h=330):
    """Black plastic, a pale LCD strip of dots, the rows of rubber keys."""
    s = 2
    im = Image.new("RGB", (w * s, h * s), (30, 31, 34))
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w * s, 6 * s], fill=(62, 64, 68))
    colours = [G.CORAL_LIT, G.LAV_LIT] + [(38, 190, 148)] * 6
    for row, y in enumerate((22, 252)):
        d.line([(24 * s, (y + 62) * s if not row else (y - 14) * s), ((w - 24) * s, (y + 62) * s if not row else (y - 14) * s)], fill=G.RULE, width=2 * s)
        for k in range(8):
            x = 26 + 97 * k
            c = colours[k] if row == 0 else (38, 190, 148)
            d.rounded_rectangle([x * s, (y + 5) * s, (x + 80) * s, (y + 51) * s], 7 * s, fill=(8, 9, 10))
            d.rounded_rectangle([x * s, y * s, (x + 80) * s, (y + 45) * s], 7 * s, fill=tuple(int(v * .72) for v in c))
            d.rounded_rectangle([(x + 2) * s, y * s, (x + 78) * s, (y + 38) * s], 6 * s, fill=c)
    return im.resize((w, h), Image.LANCZOS)
