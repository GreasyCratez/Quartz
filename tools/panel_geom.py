"""panel_geom.py - where everything sits on Quartz's nine pages, in final screen pixels (1280 x 628).

The print painter (panel_paint.py), the Blender bake (render_plates.py) and the skin (make_skin.py) all read this one file.
The bake's camera is orthographic and tilted TILT degrees, so a rectangle on the panel stays a rectangle on the screen and a
point of the panel's top lands exactly where it is written here. Things that stand up shift upwards by height * sin(TILT) * PPU.

The look: a small black FM keyboard of the middle eighties. Grained black plastic, jade rubber keys with one coral and one
lavender, blue print for voice settings and rust print for the rest, a pale LCD with a red lamp, the algorithms printed on the
panel. Beside it stands the computer that edited it: a black-on-white monitor with windows, dithers and a file selector.
"""
import math

import panel

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
CT = math.cos(math.radians(TILT))
ST = math.sin(math.radians(TILT))
PANEL_Z = 0.42
CHEEK = 34

PANEL = (39, 40, 43)
WHITE = (226, 228, 226)           # the panel's white print, a little grey
SOFT = (164, 168, 170)
RULE = (112, 116, 120)
BLUE = (160, 173, 255)            # over the keys: voice settings
RUST = (246, 156, 100)             # under the keys: everything else
JADE = (26, 138, 110)
JADE_LIT = (84, 232, 186)
CORAL = (206, 74, 68)
CORAL_LIT = (255, 142, 128)
LAV = (112, 98, 178)
LAV_LIT = (182, 168, 255)
LCD = (158, 168, 138)             # read-outs and the display
LCD_INK = (22, 28, 20)
PAPER = (212, 217, 212)           # the monitor
DOT = (18, 20, 22)
VEIL = (33, 34, 37)
LED = (255, 58, 44)

HEADER_Y = 32
COL_TOP, COL_BOT = 64, 620
TAB_H = 26
ROW0, PITCH, CELL_H = 98, 129, 124
WIN_H = 42
KNOB_R = 31
CAP_Z = 0.30                      # how high a knob's cap stands above the panel
POINTER = 84                      # the pointer picture's frame

LIVE_PAGES = ("VOICE", "OPERATOR", "ENVELOPE")
TILE_PAGES = ("OPERATOR",)
RUST_PAGES = ("LAYER", "PLAY", "FX", "FILES")
PAGES = ("QUARTZ", "OPERATOR", "ENVELOPE")
TILE_PAGES = ("QUARTZ", "OPERATOR")
PAGES = [t[0] for t in panel.TABS]


def slug(page):
    return page.lower().replace(" ", "")


def columns_x(page):
    return (470, 250, 8) if page in LIVE_PAGES else (42, 293, 8)


def cell_rect(page, c, r):
    x0, w, gap = columns_x(page)
    x = x0 + (w + gap) * c
    return (x + 5, ROW0 + PITCH * r, x + w - 5, ROW0 + PITCH * r + CELL_H)


def parts(cell):
    x0, y0, x1, y1 = cell
    return dict(knob=(x0 + 50, y0 + 66), name=(x0 + 100, y0 + 36), window=(x0 + 96, y0 + 56, x1 - 5, y0 + 56 + WIN_H))


# ---- header: the LCD and its lamp ---------------------------------------------------------------------------------------
LCD_WELL = (308, 6, 666, 56)                   # the smoked window
LCD_GLASS = (318, 13, 618, 49)
LCD_AT, LCD_CELL = (324, 19), (18, 24)         # 16 characters of 5 x 8 dots, three pixels a dot
LAMP = (643, 31)
HEAD_X = 684

LIVE_FRAME = (42, COL_TOP, 462, COL_BOT)
# ---- VOICE: the printed algorithms, the operator keys, the voice keys -----------------------------------------------------
ALG_FRAME, OPS_FRAME, KEY_FRAME = (42, 64, 462, 322), (42, 330, 462, 474), (42, 482, 462, 620)
ALGS = [(50 + 101 * (k % 4), 96 + 110 * (k // 4), 151 + 101 * (k % 4), 206 + 110 * (k // 4)) for k in range(8)]
LAMPS = [(56 + 101 * k, 366) for k in range(4)]                       # 88 x 12 bars
OP_KEYS = [(54 + 101 * k, 392, 146 + 101 * k, 454) for k in range(4)]
VOICE_KEYS = [(54 + 101 * k, 526, 146 + 101 * k, 588) for k in range(4)]

# ---- OPERATOR: the monitor with the algorithm window; operator 4 at the top --------------------------------------------------
SCREEN = (54, 76, 450, 608)                    # the lit picture
TITLE_H = 32
TILE_W, TILE_H = 148, 74
TILE_X = 168
TILE_Y = [496, 388, 280, 172]                  # operator 1 .. 4
BUS_X = 400
OUT_Y = 578


def tile(op):
    return (TILE_X, TILE_Y[op - 1], TILE_X + TILE_W, TILE_Y[op - 1] + TILE_H)


# ---- ENVELOPE ---------------------------------------------------------------------------------------------------------------
ENV_OPS = [(54 + 101 * k, 100, 146 + 101 * k, 158) for k in range(4)]
ENV_SCREEN = (54, 182, 450, 608)
ENV_GRAPH = (75, 230, 11, 8)                   # left, top, column width, height of one of the 40 steps
# ---- EDITOR: four windows, one operator each --------------------------------------------------------------------------------
ED_SCREEN = (50, 72, 1230, 612)
ED_GRAPH_Y, ED_STEP = 118, 3
ED_KEYS_Y = (252, 304)
ED_ROW, ED_ROW_H = 310, 74


def ed_window(c):
    return (56 + 295 * c, 78, 337 + 295 * c, 608)


def screens(page):
    return {"OPERATOR": [SCREEN], "ENVELOPE": [ENV_SCREEN], "EDITOR": [ED_SCREEN], "FILES": [FILE_SCREEN]}.get(page, [])


# ---- keys -------------------------------------------------------------------------------------------------------------------
EDIT_PAGES = ("VOICE", "EDITOR", "OPERATOR", "ENVELOPE", "LFO PITCH", "PLAY", "FILES")
FILE_SCREEN = (54, 76, 926, 608)
ROWS_AT = [(68, 174 + 53 * n, 910, 223 + 53 * n) for n in range(8)]
PATH = (72, 118, 520, 166)
FILE_KEYS = [("br_up", "UP", 532, 620), ("br_prev", "<", 632, 700), ("br_next", ">", 712, 780), ("br_load", "LOAD", 796, 910)]
FILE_FRAME = (42, COL_TOP, 938, COL_BOT)
VOICE_FRAME = (946, COL_TOP, 1238, COL_BOT)
BANK_CELL = (950, ROW0, 1234, ROW0 + CELL_H)
VOICE_CELL = (950, ROW0 + PITCH, 1234, ROW0 + PITCH + CELL_H)


def keys(page):
    """The rubber keys: [(parameter, which value it stands for, of how many, rectangle, label)]; how many = 1: on/off or action."""
    out = []
    if page in EDIT_PAGES:
        out += [("epatch", k, 2, (HEAD_X + 62 * k, 7, HEAD_X + 54 + 62 * k, 55), "AB"[k]) for k in range(2)]
    if page == "VOICE":
        out += [("q%d_on" % (k + 1), 1, 1, OP_KEYS[k], "OP %d" % (k + 1)) for k in range(4)]
        out += [("model", 0, 2, VOICE_KEYS[0], "RACK"), ("model", 1, 2, VOICE_KEYS[1], "COMPACT"),
                ("kmut", 1, 1, VOICE_KEYS[2], "MUTATE"), ("kback", 1, 1, VOICE_KEYS[3], "BACK")]
    if page == "ENVELOPE":
        out += [("eop", k, 4, ENV_OPS[k], "OP %d" % (k + 1)) for k in range(4)]
    return out


def flat_keys(page):
    """Keys that live on the monitor or in the print: drawn, not baked."""
    out = []
    if page == "VOICE":
        out += [("e_alg", k, 8, ALGS[k], "") for k in range(8)]
    if page == "OPERATOR":
        out += [("eop", k, 4, tile(k + 1), "") for k in range(4)]
    if page == "EDITOR":
        for c in range(4):
            x0, _, x1, _ = ed_window(c)
            m = (x0 + x1) // 2
            out += [("q%d_on" % (c + 1), 1, 1, (x0 + 10, ED_KEYS_Y[0], m - 4, ED_KEYS_Y[1]), "ON"),
                    ("eop", c, 4, (m + 4, ED_KEYS_Y[0], x1 - 10, ED_KEYS_Y[1]), "SELECT")]
    if page == "FILES":
        out += [("br_r%d" % (n + 1), 1, 1, q, "") for n, q in enumerate(ROWS_AT)]
        out += [(pid, 1, 1, (xa, 118, xb, 166), label) for pid, label, xa, xb in FILE_KEYS]
    return out


def key_colours(pid):
    return (CORAL, CORAL_LIT) if pid == "kmut" else (LAV, LAV_LIT) if pid == "kback" else (JADE, JADE_LIT)


FRAMES = {"VOICE": [(ALG_FRAME, "ALGORITHM", BLUE), (OPS_FRAME, "OPERATOR ON-OFF", BLUE), (KEY_FRAME, None, None)],
          "OPERATOR": [(LIVE_FRAME, None, None)], "ENVELOPE": [(LIVE_FRAME, "OPERATOR SELECT", BLUE)]}
SUBTITLE = {"VOICE": "four operator FM", "EDITOR": "all four operators at once", "OPERATOR": "tap a box, then set it", "ENVELOPE": "its shape in time",
            "LFO PITCH": "movement", "LAYER": "two voices at once", "PLAY": "wheel, breath, foot, chord", "FX": "tone, space and echo", "FILES": "voice banks"}
NOTES = {"FILES": [(960, 392, ["Put .syx files in the", "Banks folder, then", "turn BANK. Or tap a", "file, then LOAD.", "VOICE picks one of", "its 32 voices. They", "load into A or B."])],
         "FX": [(960, 516, ["MUTATE sets how far the", "red key on page 1 may", "change a voice."])]}

PREFIX = ("Pitch ", "Chorus ", "Delay ", "Reverb ", "LFO ", "Op ", "Porta ", "Echo ", "Pan ", "Chord ", "Breath ", "Wheel ", "Foot ")
NAMES = {"e_alg": "ALGORITHM", "e_fb": "FEEDBACK", "cut": "CUTOFF", "res": "RESONANCE", "matk": "ATTACK", "mdec": "DECAY", "mrel": "RELEASE",
         "chorus": "CHORUS", "dmix": "DELAY", "rmix": "REVERB", "o_wave": "WAVE", "o_out": "LEVEL", "o_vel": "VELOCITY", "o_on": "ON",
         "o_fixed": "MODE", "o_coarse": "COARSE", "o_fine": "FINE", "o_det": "DETUNE", "o_range": "FIX RANGE", "o_ls": "LVL SCALE",
         "o_ame": "AMP MOD", "o_ebs": "EG BIAS", "o_ar": "ATTACK", "o_d1r": "DECAY 1", "o_d1l": "D1 LEVEL", "o_d2r": "DECAY 2", "o_rr": "RELEASE",
         "o_shift": "EG SHIFT", "o_rs": "RATE SCALE", "e_rev": "REVERB RATE", "e_lwave": "WAVE", "e_lspeed": "SPEED", "e_ldelay": "DELAY",
         "e_lsync": "KEY SYNC", "e_pmd": "PITCH", "e_amd": "AMP", "e_pms": "PITCH SENS", "e_ams": "AMP SENS", "e_pr1": "RATE 1", "e_pr2": "RATE 2",
         "e_pr3": "RATE 3", "e_pl1": "LEVEL 1", "e_pl2": "LEVEL 2", "e_pl3": "LEVEL 3", "e_trans": "TRANSPOSE", "e_bendr": "BEND",
         "mode": "PLAY MODE", "split": "SPLIT KEY", "detune": "B DETUNE", "shift": "B SHIFT", "pana": "PAN A", "panb": "PAN B", "notes": "MAX NOTES",
         "efx": "EFFECT", "etime": "TIME", "epitch": "PITCH", "efb": "REPEATS", "elevel": "LEVEL", "epsel": "PAN BY", "epdir": "PAN WAY",
         "eprange": "RANGE", "e_mono": "VOICES", "e_pmode": "GLIDE MODE", "e_ptime": "GLIDE TIME", "e_mwp": "WHL PITCH", "e_mwa": "WHL AMP",
         "e_bcp": "BR PITCH", "e_bca": "BR AMP", "e_bcpb": "BR BEND", "e_bceg": "BR EG", "e_fcv": "FT VOLUME", "e_fcp": "FT PITCH",
         "e_fca": "FT AMP", "q_out": "LEVEL", "q_coarse": "FREQ", "q_ar": "ATTACK", "q_d1r": "DECAY 1", "ch1": "NOTE 2", "ch2": "NOTE 3", "ch3": "NOTE 4", "conv": "CONVERTER", "amount": "MUTATE", "chrate": "RATE",
         "chdepth": "DEPTH", "width": "WIDTH", "dtime": "TIME", "dfb": "REPEAT", "dtone": "TONE", "rsize": "SIZE", "rdamp": "DAMP",
         "voice": "VOICE", "bank": "BANK"}
ICONS = {"o_wave": "wave", "e_lwave": "lwave"}
RACK_ONLY = ("o_wave", "o_fixed", "o_range", "o_fine", "o_shift")


def short(i):
    pid = panel.params[i][0]
    return NAMES.get("q" + pid[2:] if pid[0] == "q" else pid, panel.params[i][1].upper())


def columns(page):
    """[(caption, frame rectangle, [(parameter index, cell rectangle)])] for a page's Q-Link columns."""
    if page == "FILES":
        return [(None, VOICE_FRAME, [(panel.ID["bank"], BANK_CELL), (panel.ID["voice"], VOICE_CELL)])]
    x0, w, gap = columns_x(page)
    out = []
    if page == "EDITOR":
        for c, (caption, ids) in enumerate(panel.pages[page]):
            a, b, e, f = ed_window(c)
            out.append((None, (a, b, e, f), [(i, (a + 6, ED_ROW + ED_ROW_H * r, e - 6, ED_ROW + ED_ROW_H * (r + 1) - 2)) for r, i in enumerate(ids)]))
        return out
    for c, (caption, ids) in enumerate(panel.pages[page]):
        x = x0 + (w + gap) * c
        out.append((caption, (x, COL_TOP, x + w, COL_BOT), [(i, cell_rect(page, c, r)) for r, i in enumerate(ids)]))
    return out


def cells(page):
    return [q for _, _, col in columns(page) for q in col]


def ink(page, c):
    """Blue print for the voice, rust for everything else, as on the originals of that family."""
    return RUST if page in RUST_PAGES or (page == "VOICE" and c > 0) else BLUE
