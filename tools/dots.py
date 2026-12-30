"""dots.py - a 5 x 8 dot character set, the kind every eighties LCD and home computer had, and helpers to draw with it."""
from PIL import Image, ImageDraw

_D = ("0000000000 00005F0000 0007000700 147F147F14 242A7F2A12 2313086462 3649562050 0008070300 001C224100 0041221C00 2A1C7F1C2A 08083E0808 "
      "0050300000 0808080808 0060600000 2010080402 3E5149453E 00427F4000 4261514946 2141454B31 1814127F10 2745454539 3C4A494930 0171090503 "
      "3649494936 064949291E 0036360000 0056360000 0814224100 1414141414 0041221408 0201510906 324979413E 7E1111117E 7F49494936 3E41414122 "
      "7F4141221C 7F49494941 7F09090901 3E4149497A 7F0808087F 00417F4100 2040413F01 7F08142241 7F40404040 7F020C027F 7F0408107F 3E4141413E "
      "7F09090906 3E4151215E 7F09192946 4649494931 01017F0101 3F4040403F 1F2040201F 3F4038403F 6314081463 0708700807 6151494543 007F414100 "
      "0204081020 0041417F00 0402010204 4040404040 0001020400 2054545478 7F48444438 3844444420 384444487F 3854545418 087E090102 0C5252523E "
      "7F08040478 00447D4000 2040443D00 7F10284400 00417F4000 7C04180478 7C08040478 3844444438 7C14141408 081414187C 7C08040408 4854545420 "
      "043F444020 3C4040207C 1C2040201C 3C4030403C 4428102844 0C5050503C 4464544C44 0008364100 00007F0000 0041360800 0804081008").split()
assert len(_D) == 95
FONT = [bytes.fromhex(q) for q in _D]


def char(d, x, y, code, ink, dot=3, gap=0):
    """One character, its dots dot pixels apart and dot - gap wide."""
    for cx, col in enumerate(FONT[min(94, max(0, code - 32))]):
        for cy in range(8):
            if col >> cy & 1:
                d.rectangle([x + cx * dot, y + cy * dot, x + (cx + 1) * dot - 1 - gap, y + (cy + 1) * dot - 1 - gap], fill=ink)


def width(s, dot=3):
    return (6 * len(s) - 1) * dot


def text(d, x, y, s, ink, dot=3, anchor="l"):
    """Left, middle or right of x; y is the top of the capitals (7 dots high)."""
    x = int(x - {"l": 0, "m": width(s, dot) / 2.0, "r": width(s, dot)}[anchor])
    for n, c in enumerate(s):
        char(d, x + 6 * dot * n, int(y), ord(c), ink, dot)


def dither(size, ink, dot=2, density=2):
    """The grey of a black and white screen: a checker (density 2) or a sparser grid."""
    im = Image.new("RGBA", size)
    d = ImageDraw.Draw(im)
    for y in range(0, size[1], dot):
        for x in range(0, size[0], dot):
            a, b = x // dot, y // dot
            if (a + b) % 2 == 0 if density == 2 else (a % 4 == 0 and b % 4 == 0) or (a % 4 == 2 and b % 4 == 2):
                d.rectangle([x, y, x + dot - 1, y + dot - 1], fill=ink)
    return im
