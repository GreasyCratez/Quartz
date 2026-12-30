"""panel_paint.py - the print on Quartz's panel, one picture per page, drawn from code.

    python tools/panel_paint.py          writes tools/chassis/print_<page>.png and lit_<page>.png (3 x screen pixels)

White, blue and rust print on black: the Greasy.wtf mark and the QUARTZ wordmark in the header, thin ruled boxes round every
Q-Link column as the algorithm chart has them, scale marks round every knob, the eight algorithms, and the rubber keys'
faces at rest and lit. Original lettering and layout; no maker's marks but our own.
"""
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import art  # noqa: E402
import gc_mark  # noqa: E402
import panel  # noqa: E402
import panel_geom as G  # noqa: E402

S = 3
OUT = os.path.join(HERE, "chassis")
INK, SOFT, RULE = G.WHITE, G.SOFT, G.RULE


def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(os.path.join(HERE, "fonts", name), int(round(size * S)))


def text(d, x, y, s, size, fill=INK, anchor="lm", track=0.0, kind="semi"):
    f = font(size, kind)
    if not track:
        d.text((x * S, y * S), s, font=f, fill=fill, anchor=anchor)
        return f.getlength(s) / S
    w = sum(f.getlength(c) for c in s) / S + track * (len(s) - 1)
    cx = x - w / 2.0 if anchor[0] == "m" else x - w if anchor[0] == "r" else x
    for c in s:
        d.text((cx * S, y * S), c, font=f, fill=fill, anchor="l" + anchor[1])
        cx += f.getlength(c) / S + track
    return w


def line(d, pts, fill, width):
    d.line([(x * S, y * S) for x, y in pts], fill=fill, width=int(round(width * S)), joint="curve")


def frame(d, box, title, colour):
    """A thin ruled box; its name breaks the top edge."""
    x0, y0, x1, y1 = box
    mid = y0 + 13
    if title:
        w = text(d, x0 + 18, mid, title, 21, colour, "lm", 1.6)
        line(d, [(x0 + 10, mid), (x0 + 1, mid), (x0 + 1, y1 - 1), (x1 - 1, y1 - 1), (x1 - 1, mid), (x0 + 26 + w, mid)], RULE, 1.4)
    else:
        line(d, [(x0 + 1, y0 + 2), (x0 + 1, y1 - 1), (x1 - 1, y1 - 1), (x1 - 1, y0 + 2), (x0 + 1, y0 + 2)], RULE, 1.4)


def scale(d, x, y, bipolar, steps=0):
    """Ticks round a knob, 270 degrees."""
    n = steps if 2 <= steps <= 12 else 11
    for i in range(n):
        a = math.radians(-135 + 270 * i / (n - 1.0))
        major = i in (0, n - 1) or (n % 2 == 1 and i == n // 2) or n == steps
        col = INK if major else SOFT
        r0, r1 = G.KNOB_R + 5, G.KNOB_R + (13 if bipolar and n % 2 == 1 and i == n // 2 else 11 if major else 9)
        dy = G.CAP_Z * 0.35 * G.ST * G.PPU
        line(d, [(x + r0 * math.sin(a), y - dy - r0 * math.cos(a) * G.CT), (x + r1 * math.sin(a), y - dy - r1 * math.cos(a) * G.CT)], col, 1.9 if major else 1.4)


def wordmark(im, x, y):
    """QUARTZ in wide letters: the first three cut into lines, the rest in outline."""
    f = font(32, "black")
    cx = x * S
    for n, c in enumerate("QUARTZ"):
        w = int(f.getlength(c))
        g = Image.new("L", (w + 12 * S, 44 * S))
        ImageDraw.Draw(g).text((6 * S, 22 * S), c, font=f, fill=255, anchor="lm")
        g = g.resize((int(g.width * 1.06), g.height), Image.LANCZOS)
        if n < 3:
            cut = Image.new("L", g.size)
            d = ImageDraw.Draw(cut)
            for yy in range(0, g.height, 10):
                d.rectangle([0, yy, g.width, yy + 6], fill=255)
            g = ImageChops.multiply(g, cut)
        else:
            g = ImageChops.subtract(g, g.filter(ImageFilter.MinFilter(9)))
        im.paste(INK, (int(cx - 6 * S), y * S - g.height // 2), g)
        cx += w * 1.06 + 1.5 * S
    return cx / S


def header(im, d, page):
    gc_mark.stamp(im, 48 * S, int((G.HEADER_Y - 100 / gc_mark.ASPECT / 2) * S), 100 * S, INK)
    end = wordmark(im, 162, G.HEADER_Y)
    assert end < G.LCD_WELL[0] - 4, end
    name = page.replace("LFO PITCH", "LFO / PITCH").replace("FX", "EFFECTS")
    w2 = text(d, G.W - 50, G.HEADER_Y, name, 23, INK, "rm", 2.4)
    x = max([q[3][2] for q in G.keys(page) if q[3][1] < 50] + [G.LCD_WELL[2]]) + 18
    x += text(d, x, G.HEADER_Y, G.SUBTITLE[page], 22, SOFT, "lm", 0.2, "medium")
    assert x < G.W - 50 - w2 - 14, (page, x, G.W - 50 - w2)
    line(d, [(G.CHEEK + 8, 60), (G.W - G.CHEEK - 8, 60)], RULE, 1.2)


def key_faces(im, page, lit):
    d = ImageDraw.Draw(im)
    for pid, val, many, (x0, y0, x1, y1), label in G.keys(page):
        rest, on = G.key_colours(pid)
        d.rectangle([(x0 - 1) * S, (y0 - 1) * S, (x1 + 1) * S, (y1 + 1) * S], fill=on if lit else rest)
        text(d, (x0 + x1) / 2.0, (y0 + y1) / 2.0, label, 28 if len(label) < 3 else 22 if len(label) > 6 else 24, (10, 26, 22) if lit else (255, 255, 255), "mm",
             0.4 if len(label) > 2 else 0)
    return im


def paint(page):
    im = Image.new("RGB", (G.W * S, G.H * S), G.PANEL)
    d = ImageDraw.Draw(im)
    header(im, d, page)
    for box, title, colour in G.FRAMES.get(page, []):
        frame(d, box, title, colour)
    if page == "FILES":
        frame(d, G.FILE_FRAME, None, RULE)
        frame(d, G.VOICE_FRAME, "BANK VOICE", G.RUST)
    if page == "VOICE":
        for k, q in enumerate(G.ALGS):
            art.algorithm(d, S, q[0], q[1], (q[2] - q[0], q[3] - q[1]), k, INK, SOFT)
            if k % 4:
                line(d, [(q[0], q[1] + 4), (q[0], q[3] - 4)], RULE, 1)
        line(d, [(G.ALGS[4][0] + 6, G.ALGS[4][1]), (G.ALGS[7][2] - 6, G.ALGS[4][1])], RULE, 1)
        for x, y in G.LAMPS:
            d.rectangle([(x - 3) * S, (y - 3) * S, (x + 92) * S, (y + 15) * S], fill=(10, 9, 10))
        text(d, G.VOICE_KEYS[0][0], 511, "MODEL", 22, INK, "lm", 0.8)
        text(d, G.VOICE_KEYS[2][0], 511, "NEW SOUND", 22, INK, "lm", 0.8)
    for c, (caption, box, col) in enumerate(G.columns(page)):
        if page == "EDITOR":
            break
        ink = G.ink(page, c)
        if caption:
            frame(d, box, caption, INK)
        for i, cell in col:
            p = G.parts(cell)
            par = panel.params[i]
            steps = len(par[7]) if par[6] == "choice" else int(par[4] - par[3]) + 1 if par[6] == "int" else 0
            scale(d, p["knob"][0], p["knob"][1], par[3] == -par[4], steps)
            nx = p["name"][0]
            assert nx + text(d, nx, p["name"][1], G.short(i), 23, ink, "lm", 0.8) <= cell[2] + 2, "name too wide: " + G.short(i)
    for x, y, lines in G.NOTES.get(page, []):
        for n, s in enumerate(lines):
            text(d, x, y + 30 * n, s, 22, SOFT, "lm", 0.2, "medium")
    if G.keys(page):
        key_faces(im.copy(), page, True).save(os.path.join(OUT, "lit_%s.png" % G.slug(page)))
        key_faces(im, page, False)
    im.save(os.path.join(OUT, "print_%s.png" % G.slug(page)))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for page in G.PAGES:
        paint(page)
    print("print: %d pages" % len(G.PAGES))
