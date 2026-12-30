"""Quartz skin: the live parts on top of the rendered instrument.

    python tools/make_skin.py build/params.json skins --preview docs/skin-preview

The pages are plates baked once with Blender (tools/panel_paint.py, then tools/render_all.py -> tools/chassis/). This script
needs only Pillow and writes skins/ (TUI.json, Q-Links.json, PNGs): knob pointers, live values, rubber keys cut from the
unlit and lit bakes, the LCD's sixteen characters, the printed algorithm that is chosen, and the monitor pages: operator boxes
and their routing, envelopes, the four-operator editor and the file selector. Positions come from tools/panel_geom.py, page
lists and parameter order from tools/panel.py. The previews show the program in build/demo.tsv (tests/probe.cpp --dump).
"""
import argparse, json, math, os, sys
from pathlib import Path
from PIL import Image, ImageDraw
here = Path(__file__).resolve().parent
sdk = Path(os.getenv("MPC_SDK", here.parents[2]))
sys.path.insert(0, str(sdk / "tools"))
from gen_ui import Obj, obj, entry, component_definition as comp, action, knob_filmstrip_data, overlay_component, \
    knob_overlay_data, button_data, hit_button, dump_json
import art, panel
from knob_indent_line import indent_line_strip
import panel_geom as G

ap = argparse.ArgumentParser()
ap.add_argument("params", type=Path); ap.add_argument("out", type=Path); ap.add_argument("--preview", type=Path, required=True)
args = ap.parse_args()
for path in (args.out, args.preview):
    path.mkdir(parents=True, exist_ok=True)
P = json.loads(args.params.read_text())["params"]
assert len(P) >= len(panel.params) and all(p["name"] == q[1] for p, q in zip(P, panel.params)), "panel.py and the build disagree"
ID = dict(panel.ID)
BROWSER = {p["name"]: p for p in P}          # the file browser's keys and names come after the MPE settings
P = P[:len(panel.params)] + [None] * (len(P) - len(panel.params))
for pid, name in ([("br_r%d" % n, "File Row %d" % n) for n in range(1, 9)] + [("br_n%d" % n, "File Name %d" % n) for n in range(1, 9)]
                  + [("br_up", "Files Up"), ("br_prev", "Files Prev"), ("br_next", "Files Next"), ("br_load", "Files Load"), ("br_path", "Files Path")]):
    ID[pid] = BROWSER[name]["index"]
    P[ID[pid]] = BROWSER[name]
FILE_DEMO = ["> az01-internal-sd", "> Lexar", "> My FM Banks", "* brass.syx", "strings.sysex"]     # previews only, made up
CHASSIS = here / "chassis"
INK, DOT = G.LCD_INK, G.DOT
FOCUS = G.JADE_LIT
FRAMES = 101
VALUE_SIZE = 28
DEMO = [line.split("\t") for line in (here.parent / "build/demo.tsv").read_text(encoding="utf-8").splitlines()]
assert len(DEMO) == len(panel.params), len(DEMO)
TEXT = [q[1] for q in DEMO]


def handle(i): return "Parameter %d" % i
def rect(*v): return " ".join(str(int(round(x))) for x in v)
def argb(c): return "ff%02x%02x%02x" % tuple(c[:3])


def norm(i):
    return float(DEMO[i][0]) if i < len(DEMO) else 0.0


assets = {}
defs = {"knob overlay": overlay_component("KnobOverlay", knob_overlay_data(False), "ff14161c")}
tabs, links, touch = [], [], []
ACTS = [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", "knob overlay"),
        action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]


def asset(name, make):
    if name not in assets:
        assets[name] = make()
    return name


def frame_of(name, frames, v):
    im = assets[name]
    h = im.height // frames
    f = min(frames - 1, max(0, int(round(v * (frames - 1)))))
    return im.crop((0, f * h, im.width, (f + 1) * h))


def value_label(col, size, just="left"):
    return obj(("version", 1), ("textStyle", obj(("version", 1), ("font", obj(("version", 1), ("name", "Titillium Web"),
               ("style", "SemiBold"), ("height", float(size)))), ("colour", argb(col)),
               ("justification", just + " verticallyCentred"), ("case", "Original"))), ("type", "Value"), ("handleName", "Data"))


def focus(w, h, col):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "10ffffff"), ("outlineColour", argb(col)),
                 ("backgroundInset", 1.), ("outlineThickness", 2.)), rect(0, 0, w, h), "No", "Show", "WhenFocussed")


def film(file, frames):
    return Obj([("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", file), ("numFrames", frames), ("handleName", "Data")])


def picture(name, file, frames, i, x, y):
    """A film strip that shows a parameter (no touch)."""
    im = assets[file]
    w, h = im.width, im.height // frames
    kids.append(entry(name, "Image", film(file, frames), rect(x, y, w, h), "No", "Show", "Always", remap=[("Data", handle(i))]))
    fg.alpha_composite(frame_of(file, frames, norm(i)), (int(x), int(y)))


def live_text(x, y, w, h, s, size, col, just="left"):
    """Preview only: roughly what the MPC's own value label will show."""
    ax = x if just == "left" else x + w if just == "right" else x + w / 2.0
    ImageDraw.Draw(fg).text((ax, y + h / 2), s, font=art.font(int(round(size * .72)), "bold"), fill=col,
                            anchor={"left": "l", "right": "r"}.get(just, "m") + "m")


def live(name, i, x, y, w, h, size=24, just="left", colour=INK, when=None, show=True):
    """A parameter's value as text on the big display (no touch)."""
    key = "live %d %d %d %s %s" % (w, h, size, just, argb(colour))
    if key not in defs:
        defs[key] = comp([], [entry("value", "Label", value_label(colour, size, just), rect(0, 0, w, h), "No", "Show", "Always")], "00000000",
                         ignore_mouse=True)
    kids.append(entry(name, key, obj(("version", 1), ("handleName", "Data")), rect(x, y, w, h), "No", "Hide" if when else "Show", "Always",
                      remap=[("Data", handle(i))], invalidating=[when] if when else None))
    if show:
        live_text(x, y, w, h, TEXT[i], size, colour, just)


def cell(i, q):
    """One knob with its live value: the whole cell selects its Q-Link column, the knob's own square turns it."""
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    p = G.parts(q)
    kx, ky = p["knob"]
    wx0, wy0, wx1, wy1 = p["window"]
    pid = panel.params[i][0]
    kind = G.ICONS.get(pid)
    size = G.POINTER
    r = G.KNOB_R * 0.66
    file = asset("pointer.png", lambda: indent_line_strip(size, FRAMES, (size / 2, size / 2), (r, 0), (0, -r * G.CT), sweep=270,
                                                          rho=(0.18, 0.90), width=0.16, paint=(244, 246, 244)))
    lift = (G.CAP_Z + 0.04) * G.ST * G.PPU
    px, py = int(round(kx - size / 2)), int(round(ky - lift - size / 2))
    text_w = wx1 - wx0 - 12 - (46 if kind else 0)
    key = "cell %d %d %d" % (w, h, text_w)
    if key not in defs:
        defs[key] = comp(ACTS, [focus(w, h, FOCUS),
                                entry("knob", "Knob", knob_filmstrip_data(file, FRAMES), rect(px - x0, py - y0, size, size), "No", "Show", "Always"),
                                entry("value", "Label", value_label(INK, VALUE_SIZE), rect(wx0 - x0 + 8, wy0 - y0, text_w, wy1 - wy0),
                                      "No", "Show", "Always")], "00000000")
    kids.append(entry(P[i]["name"], key, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always",
                      remap=[("Data", handle(i))]))
    touch.append((len(tabs), P[i]["name"], x0, y0, w, h))
    live_text(wx0 + 8, wy0, text_w, wy1 - wy0, TEXT[i], VALUE_SIZE, INK)
    fg.alpha_composite(frame_of(file, FRAMES, norm(i)), (px, py))
    if kind:                                                    # a picture of the choice, at the right end of its read-out
        n = len(panel.params[i][7])
        file2 = asset("icon_%s.png" % kind, lambda: art.icons(kind, (44, 34)))
        picture(P[i]["name"] + " icon", file2, n, i, wx1 - 48, wy0 + (wy1 - wy0 - 34) // 2)


def veil(name, i, q):
    """Rack-only controls are covered while the compact model is chosen; their values stay."""
    x0, y0, x1, y1 = q
    box = (x0 + 8, y0 + 22, x1 - 1, y0 + 106)
    size = (box[2] - box[0], box[3] - box[1])
    file = asset("veil_%d_%d.png" % size, lambda: art.veil(size))
    when = "IndexedEnabling/1/2/%s" % handle(ID["model"])
    kids.append(entry("rack only " + P[i]["name"], "Image", Obj([("version", 2), ("imageType", "Image"), ("colour", "0"), ("image", file)]),
                      rect(*box[:2], *size), "No", "Hide", "Always", invalidating=[when]))
    if int(round(norm(ID["model"]))) == 1:
        fg.alpha_composite(assets[file], box[:2])


# ---- page plumbing -------------------------------------------------------------------------------------------
def begin(name):
    global bg, fg, kids, bare
    bg = Image.open(CHASSIS / ("plate_%s.png" % G.slug(name))).convert("RGBA")
    assert bg.size == (G.W, G.H)
    art.lcd_ground(bg)
    bare = bg.copy()                                       # the plate before anything is drawn on it
    for q in G.screens(name):
        art.screen(bg, q)
    fg = Image.new("RGBA", bg.size)
    kids = []
    for n in range(16):                                    # the LCD, on every page
        picture("lcd %d" % n, asset("lcd.png", art.lcd_chars), 95, ID["lcd%d" % n], G.LCD_AT[0] + G.LCD_CELL[0] * n, G.LCD_AT[1])


def qmap(groups):
    q = {13 + c - 4 * r: v for c, col in enumerate(groups) for r, v in enumerate(col)}
    return Obj(("Q-Link %d" % n, q.get(n, -1)) for n in range(1, 17))


def finish(name, groups, boxes):
    num = len(tabs)
    _, key, sub = panel.TABS[num]
    assert panel.TABS[num][0] == name
    file = "page_%d.png" % num
    assets[file] = bg.convert("RGB")
    tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", key), ("fnKeySubIndex", sub),
                    ("componentDefinition", comp([], kids, "ff101012", bg_image=file)), ("qlinkBoundsData", boxes)))
    links.append(obj(("Tab", key + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"), ("Q-Links", qmap(groups))))
    im = bg.copy(); im.alpha_composite(fg)
    im.convert("RGB").save(args.preview / ("%02d-%s.png" % (num + 1, name)))
    d = ImageDraw.Draw(im)
    for b in boxes:
        x, y, w, h = map(int, b.split())
        d.rounded_rectangle((x, y, x + w, y + h), 6, outline=(60, 200, 110), width=2)
    im.convert("RGB").save(args.preview / ("%02d-%s (Q-Link frames).png" % (num + 1, name)))


LIT = {}


def lit_crop(name, box):
    if name not in LIT:
        LIT[name] = Image.open(CHASSIS / ("platelit_%s.png" % G.slug(name))).convert("RGBA")
    return LIT[name].crop(box)


def is_on(i, val, many):
    return norm(i) > 0.5 if many == 1 else int(round(norm(i) * (many - 1))) == val


def key(name, q):
    """One rubber key, both looks cut from the two bakes."""
    pid, val, many, (x0, y0, x1, y1), label = q
    i = ID[pid]
    title = P[i]["name"] + ("" if many == 1 else " " + (label or str(val)))
    b = (x0 - 3, y0 - 6, x1 + 3, y1 + 2)
    base = "key_%s_%s_%d" % (G.slug(name), pid, val)
    button(title, i, val, many, b, asset(base + "_on.png", lambda: lit_crop(name, b)), asset(base + "_off.png", lambda: bare.crop(b)))


def button(title, i, val, many, b, on, off):
    kids.append(entry(title, "Button", button_data(on, off, val, many), rect(b[0], b[1], b[2] - b[0], b[3] - b[1]), "No", "Show", "Always", remap=[("Data", handle(i))]))
    fg.alpha_composite((assets[on] if is_on(i, val, many) else assets[off]).convert("RGBA"), b[:2])
    touch.append((len(tabs), title, b[0], b[1], b[2] - b[0], b[3] - b[1]))


def flat_key(name, q):
    """A key drawn on the monitor or in the panel's print."""
    pid, val, many, (x0, y0, x1, y1), label = q
    i = ID[pid]
    title = P[i]["name"] + ("" if many == 1 else " %d" % (val + 1))
    size = (x1 - x0, y1 - y0)
    if name == "OPERATOR":                                 # the box is a live picture already
        kids.append(hit_button(title + " box", val, many, rect(x0, y0, *size), remap=[("Data", handle(i))]))
        touch.append((len(tabs), title, x0, y0, *size))
        return
    if pid == "e_alg":
        cell = bare.crop((x0, y0, x1, y1))
        button(title, i, val, many, (x0, y0, x1, y1), asset("alg_%d_on.png" % val, lambda: art.algorithm_lit(cell, val)), asset("alg_%d_off.png" % val, lambda: cell))
        return
    slug = "flat_%s_%d" % ({"<": "back", ">": "next", "": "row"}.get(label, label.lower()), size[0])
    button(title, i, val, many, (x0, y0, x1, y1), asset(slug + "_on.png", lambda: art.flat(size, label, True)), asset(slug + "_off.png", lambda: art.flat(size, label, False)))
    if pid.startswith("br_r"):                             # a row: its name on top, and the touch on top of that
        k = int(pid[4:]) - 1
        live("file %d" % k, ID["br_n%d" % (k + 1)], x0 + 16, y0, size[0] - 24, size[1], 28, "left", DOT, show=False)
        if k < len(FILE_DEMO):
            live_text(x0 + 16, y0, size[0] - 24, size[1], FILE_DEMO[k], 28, DOT)
        kids.append(hit_button(title + " touch", val, many, rect(x0, y0, *size), remap=[("Data", handle(i))]))


def operators():
    """The routing with the algorithm's name in the title bar, four boxes that fill as they sound, the frame of the chosen one."""
    x0, y0, x1, y1 = G.SCREEN
    win = (x0 + 6, y0 + 6, x1 - 6, y1 - 6)
    art.window(bg, win, None)
    words = asset("title_alg.png", lambda: art.titles(win, ["ALGORITHM %d" % n for n in range(1, 9)])[0])
    picture("algorithm title", words, 8, ID["e_alg"], *art.titles(win, ["ALGORITHM 1"])[1])
    picture("routing", asset("routing.png", art.routings), 8, ID["e_alg"], x0, y0)
    for op in range(1, 5):
        picture("operator %d level" % op, asset("box_%d.png" % op, lambda: art.operator_box(op)), art.METER + 1, ID["m%d" % op], *G.tile(op)[:2])
    picture("edited operator", asset("rings.png", art.rings), 4, ID["eop"], *art.RING_BOX[:2])


def graph(op, x, y, w, step, when=None):
    """32 columns of one operator's envelope; `when` shows them for one choice only."""
    file = asset("column_%d.png" % w, lambda: art.column(w, step))
    for n in range(32):
        i = ID["g%d_%d" % (op, n)]
        kids.append(entry("graph %d %d" % (op, n), "Image", film(file, 41), rect(x + w * n, y, w, 40 * step), "No", "Hide" if when else "Show", "Always",
                          remap=[("Data", handle(i))], invalidating=[when] if when else None))
        if when is None or int(round(norm(ID["eop"]) * 3)) == op - 1:
            fg.alpha_composite(frame_of(file, 41, norm(i)), (x + w * n, y))


def envelope():
    x0, y0, x1, y1 = G.ENV_SCREEN
    win = (x0 + 5, y0 + 5, x1 - 7, y1 - 7)
    art.window(bg, win, None)
    words = ["OP %d ENVELOPE" % n for n in range(1, 5)]
    picture("envelope title", asset("title_env.png", lambda: art.titles(win, words)[0]), 4, ID["eop"], *art.titles(win, words)[1])
    x, y, w, step = G.ENV_GRAPH
    art.graph_ground(bg, x, y, w, step)
    for op in range(1, 5):
        graph(op, x, y, w, step, "IndexedEnabling/%d/4/%s" % (op - 1, handle(ID["eop"])))


def editor():
    x0, y0, x1, y1 = G.ED_SCREEN
    bg.alpha_composite(art.dots.dither((x1 - x0 - 8, y1 - y0 - 8), DOT + (255,), 2, 4), (x0 + 4, y0 + 4))
    for c in range(4):
        q = G.ed_window(c)
        art.window(bg, q, "OPERATOR %d" % (c + 1))
        gx = (q[0] + q[2]) // 2 - 128
        art.graph_ground(bg, gx, G.ED_GRAPH_Y, 8, G.ED_STEP, False)
        graph(c + 1, gx, G.ED_GRAPH_Y, 8, G.ED_STEP)


def row(i, q):
    """One Q-Link of the editor: name, value and a bar; a sideways drag turns it."""
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    art.dots.text(ImageDraw.Draw(bg), x0 + 8, y0 + 9, G.short(i), DOT + (255,), 3)
    asset("none.png", lambda: Image.new("RGBA", (8, 16)))
    file = asset("bar.png", lambda: art.bar(w - 16))
    key_ = "editor row"
    if key_ not in defs:
        half = 140
        defs[key_] = comp(ACTS, [entry("bar", "Image", film(file, 64), rect(8, 42, w - 16, 18), "No", "Show", "Always"),
                                 entry("value", "Label", value_label(DOT, 30, "right"), rect(w - 8 - half, 2, half, 38), "No", "Show", "Always"),
                                 entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "00000000"), ("outlineColour", argb(DOT)), ("backgroundInset", 1.),
                                       ("outlineThickness", 3.)), rect(0, 0, w, h), "No", "Show", "WhenFocussed"),
                                 entry("knob", "Knob", knob_filmstrip_data("none.png", 2, "Horizontal"), rect(0, 0, w, h), "No", "Show", "Always")], "00000000")
    kids.append(entry(P[i]["name"], key_, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(i))]))
    touch.append((len(tabs), P[i]["name"], x0, y0, w, h))
    fg.alpha_composite(frame_of(file, 64, norm(i)), (x0 + 8, y0 + 42))
    live_text(x1 - 148, y0 + 2, 140, 38, TEXT[i], 30, DOT, "right")


def page(name):
    begin(name)
    if name == "VOICE":
        for k, at in enumerate(G.LAMPS):
            picture("operator %d lamp" % (k + 1), asset("lamps.png", art.lamp_bar), art.METER + 1, ID["m%d" % (k + 1)], *at)
    elif name == "OPERATOR":
        operators()
    elif name == "ENVELOPE":
        envelope()
    elif name == "EDITOR":
        editor()
    elif name == "FILES":
        x0, y0, x1, y1 = G.FILE_SCREEN
        art.window(bg, (x0 + 4, y0 + 3, x1 - 6, y1 - 1), "ITEM SELECTOR")
        x0, y0, x1, y1 = G.PATH
        live("file path", ID["br_path"], x0 + 6, y0, x1 - x0 - 6, y1 - y0, 28, "left", DOT, show=False)
        live_text(x0 + 6, y0, x1 - x0 - 6, y1 - y0, "Press LOAD: brass.syx", 28, DOT)
    for q in G.keys(name):
        key(name, q)
    for q in G.flat_keys(name):
        flat_key(name, q)
    groups, boxes = [], []
    for caption, (fx0, fy0, fx1, fy1), col in G.columns(name):
        for i, q in col:
            if name == "EDITOR":
                row(i, q)
                continue
            cell(i, q)
            if panel.params[i][0] in G.RACK_ONLY:
                veil(name, i, q)
        groups.append([i for i, _ in col])
        top, end = col[0][1][1], col[-1][1][3]
        boxes.append(rect(fx0 + 3, top - 3, fx1 - fx0 - 6, end - top + 6) if name != "EDITOR" else rect(fx0 + 3, top - 1, fx1 - fx0 - 8, end - top + 1))
    finish(name, groups, boxes)


for name in G.PAGES:
    page(name)
assets["hit_area.png"] = Image.new("RGBA", (8, 8))           # what hit_button shows: nothing
art.tile_art().save(args.params.parent / "tile_art.png")

# ---- checks ---------------------------------------------------------------------------------------------------
for a in range(len(touch)):
    for b in range(a + 1, len(touch)):
        ta, na, ax, ay, aw, ah = touch[a]; tb, nb, bx, by, bw, bh = touch[b]
        if ta == tb and ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah:
            sys.exit("touch areas overlap on page %d: %s / %s" % (ta + 1, na, nb))
placed = {n for _, n, *_ in touch}
UNSHOWN = [p[0] for p in panel.params[panel.EDIT0:]]      # patch settings show through the edit set; the rest are displays
missing = [p[0] for p in panel.params[:panel.NGLOBAL] if ID[p[0]] not in {i for c in panel.pages.values() for _, col in c for i in col} and p[0] not in ("model", "epatch", "eop", "kmut", "kback") and p[0] not in UNSHOWN]
assert not missing, "not on any page: %s" % missing
assert len(tabs) == len(panel.TABS)

total = 0
for name, im in assets.items():
    im.save(args.out / name, optimize=True)
    if not name.startswith("page_"):
        total += im.width * im.height * 4
print("skin: %d images, film strips and pictures unpack to %.1f MB (pages %.1f MB)" %
      (len(assets), total / 1e6, len(tabs) * 1280 * 628 * 4 / 1e6))
strings = [obj(("key", handle(p["index"])), ("value", p["choices"])) for p in P[:len(panel.params)] if p["choices"] and panel.params[p["index"]][6] == "choice" and p["index"] != ID["eop"]]
strings.append(obj(("key", handle(ID["eop"])), ("value", ["1", "2", "3", "4"])))
strings.append(obj(("key", handle(ID["e_alg"])), ("value", [str(n) for n in range(1, 9)])))      # a radio key picks nothing without these
info = obj(("version", 1), ("type", "CompleteDescription"))
tui = obj(("version", 1), ("componentDefinitions", obj(("version", 2), ("importFiles", []), ("localComponentDefinitions",
          [obj(("key", k), ("value", v)) for k, v in defs.items()]))), ("replacementStrings", strings), ("info", info), ("tabs", tabs))
q = obj(("version", 4), ("info", info), ("Screen Mode Q-Links", obj(("version", 4), ("map", links))),
        ("Program Mode Q-Links", qmap([[i for i, _ in col] for _, _, col in G.columns("VOICE")])))
for fn, data in (("TUI", obj(("pageData", tui))), ("Q-Links", q)):
    (args.out / (fn + ".json")).write_text(dump_json(data) + "\n", encoding="utf8")
