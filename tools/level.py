"""Volumes for the 64 programs: python tools/level.py   (twice if the first pass moves much)

Measures each program (four notes; one low note for the basses) and writes tools/bank_levels.json so the loudest 100 ms
sits at TARGET dB rms, holding the peak of a dense five-note strike under 0.89. Then regenerate: python tools/bank.py
"""
import json
import pathlib

import probe

TARGET = -19.0
root = pathlib.Path(__file__).resolve().parents[1]
exe = probe.build()
res = probe.spread(exe, [["--level", i, 2] for i in range(2)])
out, worst = {}, 0.0
for _, text in res:
    for line in text.splitlines():
        p = line.split("\t")
        if len(p) != 5:
            continue
        name, loud, peak, vol = p[1], float(p[2]), float(p[3]), float(p[4])
        change = min(TARGET - loud, -1.6 - peak)
        out[name] = round(max(-30.0, min(6.0, vol + change)), 1)
        worst = max(worst, abs(out[name] - vol))
assert len(out) == 64, len(out)
(root / "tools/bank_levels.json").write_text(json.dumps(out, indent=1))
print("levels: 64 programs, largest change %.1f dB, volumes %.1f to %.1f" % (worst, min(out.values()), max(out.values())))
