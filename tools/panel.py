"""The one contract of Quartz: parameters (order and ids are permanent once released), pages and Q-Link columns, and
src/qz_params.h for the engine. tools/make_skin.py imports it to draw the skin.

    python tools/panel.py        writes src/qz_params.h

Order: global controls, the edit set (what the voice pages show: ONE patch and one operator of it), patch A, patch B,
display values, file browser. The plugin copies between the edit set and the real patch settings.
"""
import pathlib

root = pathlib.Path(__file__).resolve().parents[1]
OFFON = ["Off", "On"]
params = []          # (id, name, default, lo, hi, unit, kind, choices, decimals)


def add(pid, name, val, lo=0, hi=99, unit="", kind="int", choices=None, dec=0):
    params.append((pid, name, val, lo, hi, unit, kind, choices, dec))


def choice(pid, name, opts, index=0):
    add(pid, name, index, 0, len(opts) - 1, "", "choice", opts)


def pct(pid, name, val, lo=0, hi=100):
    add(pid, name, val, lo, hi, "%", "float")


MODELS = ["Rack", "Compact"]
MODES = ["Single A", "Single B", "Layer", "Split"]
CONVS = ["Clean", "Late", "Early"]
EFFECTS = ["Off", "Delay", "Pan", "Chord"]
PANSEL = ["LFO", "Velocity", "Note"]
PANDIR = ["I to II", "II to I"]
TIMES = ["1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"]
LWAVES = ["Saw Up", "Square", "Triangle", "S + Hold"]
MONOS = ["Poly", "Mono"]
PORTAS = ["Full Time", "Fingered"]
OPW = ["W1", "W2", "W3", "W4", "W5", "W6", "W7", "W8"]
FMODES = ["Ratio", "Fixed"]
SHIFTS = ["Off", "48 dB", "24 dB", "12 dB"]
REVS = ["Off", "1", "2", "3", "4", "5", "6", "7"]

# ---- global -----------------------------------------------------------------------------------------------------------
add("volume", "Volume", -6.0, -40, 6, "dB", "float", dec=1)          # parameter 0: the MPC nudges it on every load
choice("model", "Model", MODELS)
choice("mode", "Play Mode", MODES)
add("split", "Split Key", 60, 21, 108)
add("detune", "B Detune", 6, -50, 50, "ct")
add("shift", "B Shift", 0, -24, 24, "st")
add("balance", "Balance", 0, -50, 50)
add("pana", "Pan A", 0, -50, 50)
add("panb", "Pan B", 0, -50, 50)
add("notes", "Max Notes", 8, 1, 16)
choice("conv", "Converter", CONVS, 1)
add("bright", "Bright", 0, -50, 50)
add("matk", "Attack", 0, -50, 50)
add("mdec", "Decay", 0, -50, 50)
add("mrel", "Release", 0, -50, 50)
choice("efx", "Note Effect", EFFECTS)
add("etime", "Echo Time", 180, 10, 1280, "ms")
add("epitch", "Echo Pitch", 0, -24, 24, "st")
add("efb", "Echo Feedback", 4, 0, 7)
add("elevel", "Echo Level", 70, 0, 99)
choice("epsel", "Pan By", PANSEL)
choice("epdir", "Pan Way", PANDIR)
add("eprange", "Pan Range", 70, 0, 99)
add("ch1", "Chord Note 2", 4, -24, 24, "st")
add("ch2", "Chord Note 3", 7, -24, 24, "st")
add("ch3", "Chord Note 4", 0, -24, 24, "st")
add("cut", "Cutoff", 18000, 60, 18000, "Hz", "log")
pct("res", "Resonance", 0)
pct("chorus", "Chorus", 0)
add("chrate", "Chorus Rate", 0.6, 0.05, 8, "Hz", "log", dec=2)
pct("chdepth", "Chorus Depth", 50)
pct("width", "Width", 100, 0, 200)
pct("dmix", "Delay", 0)
choice("dtime", "Delay Time", TIMES, 3)
pct("dfb", "Delay Repeat", 35, 0, 95)
pct("dtone", "Delay Tone", 60)
pct("rmix", "Reverb", 0)
pct("rsize", "Reverb Size", 50)
pct("rdamp", "Reverb Damp", 45)
choice("epatch", "Edit Patch", ["A", "B"])
choice("eop", "Edit Op", ["1", "2", "3", "4"])
pct("amount", "Mutate Amount", 35)
choice("kmut", "Mutate", OFFON)
choice("kback", "Go Back", OFFON)
add("voice", "File Voice", 0, 0, 32)
NGLOBAL = len(params)

# ---- one patch ---------------------------------------------------------------------------------------------------------
COMMON = [      # id, name, default, lo, hi | choices, unit
    ("alg", "Algorithm", 1, 1, 8), ("fb", "Feedback", 0, 0, 7), ("lwave", "LFO Wave", 2, LWAVES), ("lspeed", "LFO Speed", 35, 0, 99),
    ("ldelay", "LFO Delay", 0, 0, 99), ("lsync", "LFO Key Sync", 0, OFFON), ("pmd", "Pitch Depth", 0, 0, 99), ("amd", "Amp Depth", 0, 0, 99),
    ("pms", "Pitch Sens", 3, 0, 7), ("ams", "Amp Sens", 0, 0, 3), ("trans", "Transpose", 0, -24, 24, "st"),
    ("pr1", "Pitch Rate 1", 99, 0, 99), ("pr2", "Pitch Rate 2", 99, 0, 99), ("pr3", "Pitch Rate 3", 99, 0, 99),
    ("pl1", "Pitch Level 1", 50, 0, 99), ("pl2", "Pitch Level 2", 50, 0, 99), ("pl3", "Pitch Level 3", 50, 0, 99),
    ("mono", "Poly Mono", 0, MONOS), ("pmode", "Porta Mode", 0, PORTAS), ("ptime", "Porta Time", 0, 0, 99), ("bendr", "Bend Range", 2, 0, 12, "st"),
    ("rev", "Reverb Rate", 0, REVS),
    ("mwp", "Wheel Pitch", 30, 0, 99), ("mwa", "Wheel Amp", 0, 0, 99), ("bcp", "Breath Pitch", 0, 0, 99), ("bca", "Breath Amp", 0, 0, 99),
    ("bcpb", "Breath Bend", 0, -50, 50), ("bceg", "Breath EG", 0, 0, 99), ("fcv", "Foot Volume", 0, 0, 99), ("fcp", "Foot Pitch", 0, 0, 99),
    ("fca", "Foot Amp", 0, 0, 99),
]
OP = [
    ("on", "On", 1, OFFON), ("wave", "Wave", 0, OPW), ("fixed", "Mode", 0, FMODES), ("range", "Fix Range", 0, 0, 7),
    ("coarse", "Coarse", 4, 0, 63), ("fine", "Fine", 0, 0, 15), ("det", "Detune", 0, -3, 3),
    ("ar", "Attack Rate", 31, 0, 31), ("d1r", "Decay 1 Rate", 0, 0, 31), ("d1l", "Decay 1 Level", 15, 0, 15), ("d2r", "Decay 2 Rate", 0, 0, 31),
    ("rr", "Release Rate", 8, 1, 15), ("shift", "EG Shift", 0, SHIFTS), ("rs", "Rate Scaling", 0, 0, 3), ("ls", "Level Scaling", 0, 0, 99),
    ("out", "Level", 0, 0, 99), ("vel", "Velocity", 0, 0, 7), ("ebs", "EG Bias", 0, 0, 7), ("ame", "Amp Mod", 0, OFFON),
]
NCOMMON, NOP = len(COMMON), len(OP)
PER = NCOMMON + 4 * NOP


def place(prefix, label, spec, val=None):
    pid, name, d, *rest = spec
    d = d if val is None else val
    if isinstance(rest[0], list):
        choice(prefix + pid, label + name, rest[0], d)
    else:
        lo, hi = rest[:2]
        add(prefix + pid, label + name, d, lo, hi, rest[2] if len(rest) > 2 else "")


def start(spec, op):            # the plain voice: operator 1 alone, a sine
    return 99 if spec[0] == "out" and op == 0 else None


EDIT0 = len(params)
for s in COMMON:
    place("e_", "", s)
for s in OP:
    place("o_", "Op ", s, start(s, 0))
NEDIT = len(params) - EDIT0
PATCH0 = len(params)
for c, pre in enumerate("ab"):
    for s in COMMON:
        place(pre + "_", "AB"[c] + " ", s)
    for o in range(4):
        for s in OP:
            place("%s%d_" % (pre, o + 1), "%s%d " % ("AB"[c], o + 1), s, start(s, o))
SOUND = len(params)

# ---- display (never automated) ------------------------------------------------------------------------------------------
NMETER = 4
METER0 = len(params)
for o in range(4):
    add("m%d" % (o + 1), "Op %d Lamp" % (o + 1), 0, 0, 1, "", "float", dec=2)
NAME0 = len(params)
add("na", "Voice Name A", 0, 0, 1, "", "float")
add("nb", "Voice Name B", 0, 0, 1, "", "float")
add("ne", "Edit Voice Name", 0, 0, 1, "", "float")
# ---- file browser ----------------------------------------------------------------------------------------------------
BROW0 = len(params)
for n in range(8):
    choice("br_r%d" % (n + 1), "File Row %d" % (n + 1), OFFON)
for pid, name in (("br_up", "Files Up"), ("br_prev", "Files Prev"), ("br_next", "Files Next"), ("br_load", "Files Load")):
    choice(pid, name, OFFON)
BRTXT0 = len(params)
for n in range(8):
    add("br_n%d" % (n + 1), "File Name %d" % (n + 1), 0, 0, 1, "", "float")
add("br_path", "Files Path", 0, 0, 1, "", "float")
# ---- added for the DX-style panel, at the end so no earlier index moves -----------------------------------------------
# the EDITOR page: five settings of all four operators of the edited patch at once (a second edit set, like e_ / o_)
QUICK = ["on", "out", "coarse", "ar", "d1r"]
QUICK0 = len(params)
for o in range(4):
    for pid in QUICK:
        s = next(q for q in OP if q[0] == pid)
        place("q%d_" % (o + 1), "Op %d " % (o + 1), s, start(s, o))
CURVE0, NCURVE = len(params), 32          # display: each operator's envelope as 32 heights
for o in range(4):
    for n in range(NCURVE):
        add("g%d_%d" % (o + 1, n), "Op %d Graph %d" % (o + 1, n + 1), 0, 0, 1, "", "float", dec=2)
LCD0, NLCD = len(params), 16              # display: the 16 characters of the LCD, (code - 32) / 94
for n in range(NLCD):
    add("lcd%d" % n, "LCD %d" % (n + 1), 0, 0, 1, "", "float", dec=2)
# the banks found in the Banks folder, on a knob: works where there is no touch screen. 0 = none
BANK0 = len(params)
add("bank", "Bank", 0, 0, 99)
TOTAL = len(params)
# what the LCD calls a setting: nine characters, seven for an operator's
LCDG = dict(volume="VOLUME", model="MODEL", mode="PLAY", split="SPLIT", detune="B DETUNE", shift="B SHIFT", balance="BALANCE", pana="PAN A",
            panb="PAN B", notes="NOTES", conv="CONVERT", bright="BRIGHT", matk="ATTACK", mdec="DECAY", mrel="RELEASE", efx="EFFECT", etime="ECHO TIME",
            epitch="ECHO PTCH", efb="ECHO REPT", elevel="ECHO LVL", epsel="PAN BY", epdir="PAN WAY", eprange="PAN RANGE", ch1="CHORD 2",
            ch2="CHORD 3", ch3="CHORD 4", cut="CUTOFF", res="RESO", chorus="CHORUS", chrate="CHO RATE", chdepth="CHO DEPTH", width="WIDTH",
            dmix="DELAY", dtime="DLY TIME", dfb="DLY REPT", dtone="DLY TONE", rmix="REVERB", rsize="REV SIZE", rdamp="REV DAMP", amount="MUTATE")
LCDC = dict(alg="ALGORITHM", fb="FEEDBACK", lwave="LFO", lspeed="LFO SPEED", ldelay="LFO DELAY", lsync="LFO SYNC", pmd="PMD", amd="AMD", pms="PMS",
            ams="AMS", trans="TRANSPOSE", pr1="PEG R1", pr2="PEG R2", pr3="PEG R3", pl1="PEG L1", pl2="PEG L2", pl3="PEG L3", mono="VOICES",
            pmode="PORTA", ptime="PORTA", bendr="BEND", rev="REV RATE", mwp="WHL PITCH", mwa="WHL AMP", bcp="BR PITCH", bca="BR AMP",
            bcpb="BR BEND", bceg="BR EG", fcv="FT VOLUME", fcp="FT PITCH", fca="FT AMP")
LCDO = dict(on="ON/OFF", wave="WAVE", fixed="MODE", range="RANGE", coarse="FREQ", fine="FINE", det="DETUNE", ar="AR", d1r="D1R", d1l="D1L", d2r="D2R",
            rr="RR", shift="SHIFT", rs="RATE SC", ls="LVL SC", out="LEVEL", vel="VELOC", ebs="EG BIAS", ame="AMP MOD")
ID = {p[0]: i for i, p in enumerate(params)}
assert len(ID) == TOTAL

# ---- pages -----------------------------------------------------------------------------------------------------------------
TABS = [("VOICE", 0, 0), ("EDITOR", 1, 0), ("OPERATOR", 2, 0), ("ENVELOPE", 2, 1), ("LFO PITCH", 3, 0), ("LAYER", 4, 0), ("PLAY", 4, 1), ("FX", 5, 0),
        ("FILES", 5, 1)]
_P = {
    "VOICE": [("TONE", "e_alg e_fb bright cut"), ("SHAPE", "matk mdec mrel res"), ("MIX", "volume chorus dmix rmix")],
    "EDITOR": [("OP %d" % o, "q%d_out q%d_coarse q%d_ar q%d_d1r" % (o, o, o, o)) for o in range(1, 5)],
    "OPERATOR": [("SOUND", "o_wave o_out o_vel o_on"), ("PITCH", "o_fixed o_coarse o_fine o_det"), ("MORE", "o_range o_ls o_ame o_ebs")],
    "ENVELOPE": [("ENVELOPE", "o_ar o_d1r o_d1l o_d2r"), ("KEY OFF", "o_rr o_shift o_rs e_rev"), ("OUTPUT", "o_out o_vel o_ls o_ebs")],
    "LFO PITCH": [("LFO", "e_lwave e_lspeed e_ldelay e_lsync"), ("DEPTH", "e_pmd e_amd e_pms e_ams"), ("PITCH RATES", "e_pr1 e_pr2 e_pr3 e_trans"),
                  ("PITCH LEVELS", "e_pl1 e_pl2 e_pl3 e_bendr")],
    "LAYER": [("TWO VOICES", "mode split detune shift"), ("PLACE", "balance pana panb notes"), ("ECHO", "efx etime epitch efb"),
              ("PAN / ECHO", "elevel epsel epdir eprange")],
    "PLAY": [("MONO", "e_mono e_pmode e_ptime"), ("WHEEL / BREATH", "e_mwp e_mwa e_bcp e_bca"), ("BREATH / FOOT", "e_bcpb e_bceg e_fcv e_fcp"),
             ("CHORD", "ch1 ch2 ch3 e_fca")],
    "FX": [("OUTPUT", "conv cut res amount"), ("CHORUS", "chorus chrate chdepth width"), ("DELAY", "dmix dtime dfb dtone"), ("REVERB", "rmix rsize rdamp")],
    "FILES": [("BANKS", "bank voice")],
}
pages = {k: [(cap, [ID[i] for i in ids.split()]) for cap, ids in v] for k, v in _P.items()}
PROGRAM_MODE = [["e_alg", "e_fb", "bright", "cut"], ["matk", "mdec", "mrel", "res"], ["mode", "detune", "o_out", "o_coarse"],
                ["volume", "chorus", "dmix", "rmix"]]


def header():
    def q(s):
        return '"%s"' % s
    o = ["// generated by tools/panel.py - do not edit", "#pragma once", '#include "mpc_plugin.h"', "", "namespace qz {"]
    for k, v in (("kGlobal", NGLOBAL), ("kEdit", EDIT0), ("kEditN", NEDIT), ("kPatch", PATCH0), ("kPerPatch", PER), ("kCommon", NCOMMON),
                 ("kOpN", NOP), ("kSound", SOUND), ("kMeter", METER0), ("kName", NAME0), ("kBrKey", BROW0), ("kBrTxt", BRTXT0), ("kQuick", QUICK0), ("kQuickN", len(QUICK)),
                 ("kCurve", CURVE0), ("kCurveN", NCURVE), ("kLcd", LCD0), ("kLcdN", NLCD), ("kBank", BANK0), ("kCount", TOTAL)):
        o.append("constexpr int %s = %d;" % (k, v))
    o += ["constexpr int k%s = %d;" % (p[0], i) for i, p in enumerate(params[:NGLOBAL])]
    o.append("enum { " + ", ".join("c_%s" % s[0] for s in COMMON) + " };")
    o.append("enum { " + ", ".join("p_%s" % s[0] for s in OP) + " };")
    o.append("static const int kQuickField[%d] = {%s};" % (len(QUICK), ", ".join("p_" + q for q in QUICK)))
    for name, spec, table in (("kLcdGlobal", params[:NGLOBAL], LCDG), ("kLcdCommon", COMMON, LCDC), ("kLcdOp", OP, LCDO)):
        o.append("static const char* const %s[] = {%s};" % (name, ", ".join(q(table[s[0]]) if s[0] in table else "nullptr" for s in spec)))
    o += ["struct Desc { const char* id; const char* name; float def, lo, hi; const char* unit; int kind, dec; const char* choices; };",
          "static const Desc kDesc[kCount] = {"]
    kinds = {"float": 0, "log": 1, "int": 2, "choice": 3}
    for pid, name, val, lo, hi, unit, kind, ch, dec in params:
        # no unit: the MPC would print it after the value text, which formatValue already ends with it
        o.append("{%s,%s,%r,%r,%r,%s,%d,%d,%s}," % (q(pid), q(name), float(val), float(lo), float(hi), q(""), kinds[kind], dec,
                                                 q("|".join(ch)) if ch else "nullptr"))
    o += ["};", "inline mpc::Param descriptor(int i) {",
          "    const Desc& d = kDesc[i];",
          "    mpc::Param p;",
          "    if (d.kind == 3) { std::vector<std::string> c; std::string s; for (const char* q = d.choices; ; ++q) { if (*q == '|' || !*q) { c.push_back(s); s.clear(); if (!*q) break; } else s += *q; } p = mpc::choiceParam(d.id, d.name, c, (int)d.def); }",
          "    else if (d.kind == 2) p = mpc::intParam(d.id, d.name, (int)d.lo, (int)d.hi, (int)d.def, d.unit);",
          "    else if (d.kind == 1) p = mpc::logParam(d.id, d.name, d.lo, d.hi, d.def, d.unit, d.dec);",
          "    else p = mpc::floatParam(d.id, d.name, d.lo, d.hi, d.def, d.unit, d.dec);",
          "    return p;", "}", "} // namespace qz", ""]
    return "\n".join(o)


if __name__ == "__main__":
    (root / "src/qz_params.h").write_text(header(), encoding="utf-8")
    print("panel: %d parameters (%d global, %d edit, %d a patch)" % (TOTAL, NGLOBAL, NEDIT, PER))
