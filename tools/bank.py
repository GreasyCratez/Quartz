"""Quartz's 64 programs, all our own, and src/qz_bank.h.

    python tools/bank.py            writes src/qz_bank.h (volumes from tools/bank_levels.json, made by tools/level.py)

An operator line is: ratio wave level attack decay1 decaylevel decay2 release [key=value ...]; operators are listed 1..4.
ratio may be a number from the ratio table or F<range>:<coarse>:<fine> for a fixed frequency.
"""
import json
import pathlib

import panel

root = pathlib.Path(__file__).resolve().parents[1]
MULS = [0.5] + list(range(1, 16))
RATIOS = sorted((m * d, m, d) for m in MULS for d in (1.0, 1.41, 1.57, 1.73))
OFF = "1 1 0 31 0 15 0 8"


def op(text):
    a = text.split()
    r, wave, out, ar, d1r, d1l, d2r, rr = a[:8]
    o = dict(wave=int(wave) - 1, out=int(out), ar=int(ar), d1r=int(d1r), d1l=int(d1l), d2r=int(d2r), rr=int(rr))
    if r.startswith("F"):
        o["fixed"], (o["range"], o["coarse"], o["fine"]) = 1, [int(x) for x in r[1:].split(":")]
    else:
        v = float(r)
        best = min(((abs((m + f / 16.0 if m >= 1 else (8 + f) / 16.0) * d - v), f, i) for i, (_, m, d) in enumerate(RATIOS)
                    for f in range(16 if m >= 1 else 8)))
        assert best[0] < 0.012 * max(1, v), "no ratio near " + r
        o["coarse"], o["fine"] = best[2], best[1]
    for extra in a[8:]:
        k, x = extra.split("=")
        o[k] = int(x)
    return o


class P:
    def __init__(self, name, alg, fb, ops, b=None, **kw):
        self.name, self.alg, self.fb, self.ops, self.b, self.kw = name, alg, fb, ops, b, kw


def patch_values(prefix, spec):
    out = {}
    common = {s[0] for s in panel.COMMON}
    out[prefix + "_alg"], out[prefix + "_fb"] = spec.alg, spec.fb
    for k, v in spec.kw.items():
        if k in common:
            out["%s_%s" % (prefix, k)] = v
    for n in range(4):
        line = spec.ops[n] if n < len(spec.ops) else OFF
        for k, v in op(line).items():
            out["%s%d_%s" % (prefix, n + 1, k)] = v
    return out


def values(spec):
    common = {s[0] for s in panel.COMMON}
    out = patch_values("a", spec)
    if spec.b:
        out.update(patch_values("b", spec.b))
        out["mode"] = spec.kw.get("mode", 2)
    for k, v in spec.kw.items():
        if k not in common:
            assert k in panel.ID, "unknown setting " + k
            out[k] = v
    return out


# ---- basses: what these machines are loved for ----------------------------------------------------------------------------
BASS = [
    P("Solid Floor", 1, 5, ["1 1 99 31 11 11 3 10", "1 1 74 31 14 7 0 10 vel=3", "1 1 62 31 17 4 0 10 vel=2", "1 1 55 31 16 6 0 10"], mono=1),
    P("Wood Upright", 5, 3, ["1 1 99 31 13 9 6 9", "1 1 70 31 17 5 0 9 vel=3 ls=20", "1 1 76 31 16 3 0 10", "5 1 52 31 21 0 0 11 vel=4"]),
    P("Latex Snap", 1, 6, ["1 1 99 31 9 12 4 10", "1 5 68 31 16 6 0 10 vel=4", "3 1 60 31 19 3 0 10", "1 1 58 31 12 10 0 10"], mono=1),
    P("Deep Quartz", 3, 4, ["0.5 1 99 31 8 13 3 9", "1 1 66 31 13 8 0 9 vel=2", "2 1 55 31 16 4 0 9", "1 2 60 31 14 9 0 9"], mono=1),
    P("Hollow Log", 1, 0, ["1 3 99 31 12 10 4 9", "1 1 70 31 15 7 0 9 vel=3", "2 1 58 31 18 0 0 9", OFF]),
    P("Saw Pedal", 1, 7, ["1 1 99 31 6 13 2 10", "1 1 71 31 10 11 0 10 vel=2", "1 6 56 31 12 9 0 10", "1 1 62 31 9 12 0 10"], mono=1, ptime=22, pmode=1),
    P("Rubber Coil", 5, 6, ["1 2 99 31 12 10 2 10", "0.5 1 76 31 15 6 0 10 vel=3", "1.0 4 72 31 14 8 0 10", "1 1 66 31 16 4 0 10"]),
    P("Thumb Press", 4, 5, ["1 1 99 31 10 11 4 10", "7 1 44 31 22 0 0 11 vel=5", "1 1 70 31 14 8 0 10 vel=3", "1 1 60 31 15 7 0 10"]),
    P("Square Root", 1, 0, ["1 1 99 31 7 13 2 10", "2 1 76 31 9 12 0 10 vel=2", "1 1 0 31 0 15 0 8", OFF], mono=1),
    P("Growl Stone", 2, 6, ["1 1 99 31 8 12 3 10", "1 2 76 22 10 10 0 10 vel=3", "0.5 1 66 31 0 15 0 10", "1.0 5 60 18 9 11 0 10"], mono=1),
    P("Picked Flat", 1, 4, ["1 6 99 31 14 9 4 10", "1 1 68 31 18 5 0 10 vel=4", "4 1 52 31 20 0 0 11", "1 1 50 31 15 6 0 10"]),
    P("Sub Marble", 8, 0, ["0.5 1 99 31 6 13 2 9", "1 2 72 31 12 9 0 9", OFF, OFF], trans=0, mono=1),
    P("Knock Wood", 3, 2, ["1 1 99 31 15 8 7 10", "1 7 66 31 20 2 0 10 vel=4", "1.57 1 55 31 23 0 0 11", "1 1 60 31 17 5 0 10"]),
    P("Twin Low", 5, 4, ["1 1 96 31 9 12 3 10 det=2", "1 1 70 31 13 8 0 10 vel=2", "1 1 96 31 9 12 3 10 det=-2", "2 1 64 31 14 7 0 10"]),
    P("Fretless Vein", 1, 3, ["1 2 99 24 8 12 2 8", "1 1 68 24 11 10 0 8 vel=3", "1 1 52 20 10 9 0 8", OFF], mono=1, ptime=34, pmode=1, pmd=6, lspeed=34, ldelay=40),
    P("Acid Shard", 1, 6, ["1 8 99 31 9 11 5 10", "1 2 80 31 15 4 0 10 vel=5", "1 1 62 31 14 6 0 10", "1 1 50 31 0 15 0 10"], mono=1, ptime=18, pmode=1),
]
KEYS = [
    P("Glass Tines", 5, 3, ["1 1 99 31 8 8 5 8", "1 1 62 31 10 6 3 8 vel=4 ls=30", "1 1 80 31 9 8 6 8", "14 1 48 31 18 0 0 9 vel=5 rs=1"], chorus=28.0, rmix=14.0),
    P("Suitcase Glow", 5, 4, ["1 1 96 31 7 9 5 8 det=1", "1 1 66 31 11 7 2 8 vel=4", "1 1 90 31 9 6 5 8 det=-1", "1 2 58 31 13 4 0 8 vel=3"], chorus=35.0, pmd=0),
    P("Reed Table", 5, 5, ["1 2 94 31 9 8 5 9", "1 1 68 31 12 7 3 9 vel=4", "2 1 62 31 12 6 4 9", "3 1 55 31 15 2 0 9 vel=4"], rmix=10.0),
    P("Night Lounge", 3, 2, ["1 1 99 31 8 9 5 7", "1 1 58 31 9 8 3 7 vel=3", "7 1 40 31 19 0 0 9 vel=5", "1 3 55 31 11 8 0 7"], chorus=40.0, rmix=22.0),
    P("Crystal Stage", 5, 2, ["1 1 99 31 8 8 5 8", "1 1 64 31 11 5 2 8 vel=3", "4 1 62 31 12 3 3 8", "1 1 60 31 14 2 0 8 vel=4"],
      b=P("", 5, 0, ["2 1 76 31 11 5 4 8", "7 1 45 31 17 0 0 9", OFF, OFF]), balance=-12, detune=5, panb=18, pana=-10, chorus=18.0, rmix=16.0),
    P("Toy Felt", 5, 0, ["2 1 92 31 12 6 4 9", "6 1 52 31 17 0 0 9 vel=4", "1 2 80 31 11 7 4 9", "1 1 50 31 15 2 0 9"], rmix=12.0),
    P("Grit Piano", 4, 6, ["1 1 99 31 9 9 5 9", "1 6 60 31 13 5 3 9 vel=5", "3 1 56 31 14 4 2 9 vel=3", "1 1 68 31 10 8 3 9"]),
    P("Wide Electric", 5, 3, ["1 1 90 31 8 9 5 8", "1 1 64 31 10 6 3 8 vel=4", "1 1 82 31 8 9 5 8 det=3", "12 1 42 31 19 0 0 9 vel=4"],
      b=P("", 5, 3, ["1 1 90 31 8 9 5 8 det=-2", "1 1 60 31 10 6 3 8 vel=4", "1 2 70 31 8 9 5 8", "1 1 56 31 12 5 2 8"]), pana=-38, panb=38, detune=7, chorus=20.0),
]
BELLS = [
    P("Ice Bell", 5, 0, ["1 1 96 31 7 6 6 4", "3.46 1 72 31 9 5 4 4 vel=3", "2 1 76 31 8 6 6 4", "7 1 66 31 10 3 4 4"], rmix=30.0),
    P("Cathedral Chime", 3, 0, ["1 1 99 31 6 7 5 3", "1.41 1 74 31 8 6 4 3", "2.82 1 60 31 10 2 3 3", "5 1 56 31 7 6 5 3"], rmix=38.0, rsize=72.0),
    P("Music Box", 5, 2, ["2 1 92 31 11 3 7 6", "8 1 58 31 14 1 0 6", "4 1 74 31 13 2 8 6", "12.56 1 46 31 18 0 0 7"], trans=12, rmix=24.0),
    P("Tubular Ray", 2, 3, ["1 1 99 31 7 7 5 4", "3.14 1 70 31 8 6 4 4 vel=3", "1.73 2 56 31 9 5 3 4", "4 1 58 31 11 2 2 4"], rmix=26.0),
    P("Gamelan Plate", 5, 0, ["1 4 99 31 10 5 6 5", "2.82 1 70 31 13 3 3 5 vel=4", "4.71 1 68 31 11 3 6 5", "1.57 1 66 31 13 2 3 5"], rmix=20.0),
    P("Frost Vibes", 5, 0, ["1 1 99 31 9 7 6 6 ame=1", "4 1 54 31 13 2 3 6 vel=4", "1 3 62 31 10 6 6 6 ame=1", "10 1 38 31 18 0 0 7"], ams=1, amd=34, lspeed=45, rmix=18.0),
]
ORGANS = [
    P("Drawn Stops", 8, 4, ["0.5 1 90 31 0 15 0 10", "1 1 92 31 0 15 0 10", "2 1 80 31 0 15 0 10", "3 1 76 31 0 15 0 10"], pmd=4, lspeed=45, chorus=30.0),
    P("Perc Console", 7, 3, ["1 1 90 31 0 15 0 10", "2 1 82 31 0 15 0 10", "4 1 88 31 16 0 0 10", "8 1 40 31 0 15 0 10"], chorus=45.0, chrate=5.2),
    P("Half Pipes", 8, 0, ["0.5 2 86 24 0 15 0 9", "1 7 78 24 0 15 0 9", "2 3 74 24 0 15 0 9", "4 4 66 24 0 15 0 9"], rmix=30.0, chorus=15.0),
    P("Combo Buzz", 6, 6, ["1 5 82 31 0 15 0 11", "2 5 76 31 0 15 0 11", "4 7 68 31 0 15 0 11", "1 1 66 31 0 15 0 11"], pmd=10, pms=3, lspeed=47),
    P("Rotor Smoke", 8, 5, ["1 1 90 31 0 15 0 9 det=3 ame=1", "1 1 90 31 0 15 0 9 det=-3", "2.0 2 72 31 0 15 0 9", "6 1 56 31 0 15 0 9"],
      ams=1, amd=20, lspeed=52, chorus=55.0, chrate=6.0, rmix=12.0),
    P("Chapel Reeds", 2, 5, ["1 2 90 22 0 15 0 8", "1 1 58 22 0 15 0 8", "2 1 50 22 0 15 0 8", "1 4 52 22 0 15 0 8"],
      b=P("", 8, 0, ["0.5 1 80 20 0 15 0 8", "2 1 60 20 0 15 0 8", OFF, OFF]), balance=-14, rmix=40.0, rsize=74.0, pana=-20, panb=20),
]
CLAVS = [
    P("Claw Funk", 1, 5, ["1 1 99 31 13 9 8 11", "3 1 74 31 14 8 6 11 vel=3", "1 1 66 31 12 9 5 11", "1 1 60 31 10 10 5 11"]),
    P("Pulse Clav", 3, 6, ["2 7 96 31 14 8 8 11", "1 1 72 31 15 7 5 11 vel=4", "5 1 62 31 17 3 0 11", "1 6 60 31 12 9 6 11"], trans=-12),
    P("Harpsi Cut", 5, 6, ["1 5 90 31 11 8 8 10", "3 1 70 31 12 9 6 10 vel=2", "4 1 74 31 13 6 8 10", "1 1 68 31 11 8 6 10"]),
    P("Wah Splinter", 2, 6, ["1 8 99 31 12 10 7 11", "2 2 72 23 13 8 4 11 vel=5", "1 1 60 31 0 15 0 11", "5 1 55 31 15 5 0 11"], trans=-12, cut=5200.0, res=38.0),
]
BRASS = [
    P("Brass Facet", 2, 6, ["1 1 99 19 6 14 0 9", "1 1 72 16 8 12 0 9 vel=4", "1 1 64 17 9 11 0 9 det=2", "1 1 56 15 8 11 0 9 det=-2"], pmd=5, ldelay=45, rmix=14.0),
    P("Soft Horns", 3, 4, ["1 1 99 15 0 15 0 8", "1 1 63 13 7 12 0 8 vel=3", "1 2 46 14 0 15 0 8", "1 1 66 14 8 12 0 8"], rmix=24.0, chorus=15.0),
    P("Stab Section", 4, 7, ["1 1 99 24 11 12 4 10", "1 1 74 22 12 9 0 10 vel=4", "1 6 58 22 13 9 0 10", "2 1 52 24 14 7 0 10"],
      b=P("", 4, 6, ["2 1 76 23 11 12 4 10", "2 1 62 22 12 9 0 10", "1 1 52 22 13 9 0 10", "1 1 40 24 14 7 0 10"]), balance=-18, detune=9, pana=-25, panb=25, rmix=12.0),
    P("Synth Brass Ray", 5, 6, ["1 2 92 18 7 13 0 9 det=2", "1 1 74 15 9 11 0 9 vel=2", "1 2 92 18 7 13 0 9 det=-2", "1 1 72 14 8 11 0 9"], chorus=30.0),
    P("Muted Cone", 1, 3, ["1 1 99 20 0 15 0 10", "1 4 70 16 10 11 0 10 vel=4", "3 1 46 18 11 9 0 10", OFF], mono=1, pmd=12, lspeed=38, ldelay=55, pms=3, ptime=10, pmode=1),
]
PLUCKS = [
    P("Koto Chip", 5, 3, ["1 1 99 31 12 6 7 7", "3 1 70 31 16 4 0 7 vel=4", "1 7 60 31 14 3 6 7", "7 1 52 31 19 0 0 8"], rmix=18.0),
    P("Nylon Shard", 3, 4, ["1 2 99 31 12 6 7 8", "1 1 62 31 14 7 4 8 vel=4", "3 1 46 31 18 0 0 8", "1 1 56 31 13 6 3 8"], rmix=12.0),
    P("Marimba Log", 5, 0, ["1 1 99 31 16 0 0 9", "4 1 66 31 20 0 0 9 vel=4", "4 1 60 31 19 0 0 9", "1.41 1 40 31 22 0 0 9"], rmix=14.0),
    P("Kalimba Drop", 5, 0, ["1 1 99 31 14 2 6 8", "7.07 1 52 31 21 0 0 9 vel=3", "3 8 56 31 17 0 0 8", "1 1 48 31 18 0 0 8"], trans=12, dmix=22.0, rmix=14.0),
    P("Sync String", 1, 6, ["1 6 99 31 10 8 7 8", "2 1 66 31 11 9 6 8 vel=3", "1 1 55 31 12 8 5 8", "3 1 50 31 13 7 4 8"]),
    P("Echo Shards", 7, 0, ["1 4 94 31 15 2 7 8", "2 5 72 31 17 0 0 8", "3 1 70 31 16 0 0 8", "5 1 50 31 20 0 0 9"], efx=1, etime=270, efb=5, elevel=75, rmix=20.0),
]
PADS = [
    P("Smoke Pad", 5, 4, ["1 2 88 12 0 15 0 6 det=2", "1 1 56 10 6 12 0 6", "1 1 88 11 0 15 0 6 det=-3", "2 1 48 9 5 11 0 6"], chorus=45.0, rmix=34.0, pmd=5, lspeed=30),
    P("Aurora Glass", 7, 2, ["1 1 86 11 0 15 0 5", "2 5 66 9 0 15 0 5", "3 1 62 10 0 15 0 5", "7 1 44 8 5 9 0 5"], rmix=45.0, rsize=72.0, chorus=30.0),
    P("Slow Crystal", 2, 3, ["1 1 96 11 0 15 0 5", "1 2 60 9 4 11 0 5", "2 1 54 10 0 15 0 5", "3.14 1 46 8 5 8 0 5"],
      b=P("", 2, 5, ["1 1 90 10 0 15 0 5", "1 1 58 9 4 11 0 5", "1 1 48 10 0 15 0 5", "1 1 50 10 0 15 0 5"]), detune=10, pana=-42, panb=42, rmix=36.0),
    P("Choir Vapor", 5, 0, ["1 2 90 12 0 15 0 6", "1 3 58 11 0 15 0 6", "3 8 64 12 0 15 0 6", "1 1 44 11 0 15 0 6"], pmd=9, lspeed=40, ldelay=30, chorus=55.0, rmix=30.0),
    P("Winter Bows", 4, 6, ["1 1 99 13 0 15 0 7", "1 1 64 14 0 15 0 7 vel=2", "3 1 40 12 0 15 0 7", "1 2 54 11 0 15 0 7"], pmd=8, lspeed=39, ldelay=42, chorus=35.0, rmix=26.0),
    P("Halo Drift", 8, 3, ["1 4 92 13 0 15 0 4 det=3 ame=1", "1.5 1 78 12 0 15 0 4 det=-3", "2 7 72 11 0 15 0 4 ame=1", "4 8 62 11 0 15 0 4"], ams=2, amd=30, lspeed=14, rmix=48.0, rsize=80.0),
]
DRUMS = [
    P("Tuned Thump", 1, 4, ["1 1 99 31 16 0 0 10", "1 1 70 31 19 0 0 10", "0.71 1 58 31 22 0 0 11", OFF], trans=-24, pl3=60, pl1=50, pr1=72, pr3=99),
    P("Clay Toms", 5, 3, ["1 1 99 31 14 0 0 9", "1.41 1 66 31 18 0 0 9 vel=4", "1.57 4 60 31 16 0 0 9", "3 1 52 31 20 0 0 10"], trans=-12),
    P("Tin Snare", 1, 7, ["1 1 99 31 17 0 0 10", "F4:40:3 1 78 31 18 0 0 10", "F6:52:7 1 84 31 0 15 0 10", "F7:60:11 1 80 31 17 0 0 10"], trans=-12),
    P("Ice Hats", 1, 7, ["F6:50:0 1 92 31 19 0 0 11", "F5:33:5 8 88 31 0 15 0 11", "F7:44:9 1 90 31 0 15 0 11", "F6:61:13 1 84 31 0 15 0 11"]),
]
FX = [
    P("Data Rain", 3, 6, ["3 5 92 31 14 3 0 7", "7 1 70 31 0 15 0 7 ame=1", "11 6 62 31 0 15 0 7", "1.41 1 70 31 0 15 0 7"], lwave=3, lspeed=62, pmd=50, pms=6, ams=3, amd=40, dmix=35.0, rmix=30.0),
    P("Formant Ghost", 5, 3, ["1 1 92 16 0 15 0 6", "F3:40:0 1 68 16 0 15 0 6", "1 1 76 15 0 15 0 6", "F4:44:0 1 62 15 0 15 0 6"], pmd=10, lspeed=37, ldelay=30, mono=1, ptime=30, chorus=30.0, rmix=25.0),
    P("Rising Shaft", 2, 7, ["1 1 90 14 0 15 0 4", "1.57 2 70 8 0 15 0 4", "2.82 1 58 7 0 15 0 4", "3.46 1 66 7 0 15 0 4"], pl3=30, pl1=62, pl2=66, pr1=18, pr2=12, pr3=20, rmix=44.0, dmix=25.0),
]
PROGRAMS = BASS + KEYS + BELLS + ORGANS + CLAVS + BRASS + PLUCKS + PADS + DRUMS + FX


def main():
    names = [p.name for p in PROGRAMS]
    assert len(PROGRAMS) == 64 and len(set(names)) == 64, len(PROGRAMS)
    lv = root / "tools/bank_levels.json"
    levels = json.loads(lv.read_text()) if lv.exists() else {}
    o = ["// generated by tools/bank.py - do not edit", "#pragma once", "namespace qz {",
         "struct SetP { int id; float v; };", "struct Program { const char* name; const char* second; const SetP* set; int count; };"]
    rows, nonsine = [], 0
    for n, p in enumerate(PROGRAMS):
        v = values(p)
        v["volume"] = levels.get(p.name, -6.0)
        if any(v.get("%s%d_wave" % (s, k), 0) and v.get("%s%d_out" % (s, k), 0) for s in "ab" for k in range(1, 5)):
            nonsine += 1
        items = []
        for k, x in v.items():
            i = panel.ID[k]
            _, _, d, lo, hi = panel.params[i][:5]
            assert lo <= x <= hi, "%s: %s = %s" % (p.name, k, x)
            if x != d:
                items.append((i, x))
        o.append("static const SetP kP%d[] = {%s};" % (n, ", ".join("{%d,%rf}" % (i, float(x)) for i, x in sorted(items))))
        rows.append('{"%s", "%s", kP%d, %d}' % (p.name, "Voice B" if not p.b else p.name, n, len(items)))
    o += ["static const Program kPrograms[] = {", ",\n".join(rows), "};", "constexpr int kProgramCount = %d;" % len(PROGRAMS), "} // namespace qz", ""]
    (root / "src/qz_bank.h").write_text("\n".join(o), encoding="utf-8")
    assert nonsine >= 24, nonsine
    print("bank: %d programs, %d use waves other than the sine" % (len(PROGRAMS), nonsine))


if __name__ == "__main__":
    main()
