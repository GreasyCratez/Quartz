"""Does the sound follow every Q-Linked control? python tools/qlinks.py   (after a build; 2 processes)"""
import json
import pathlib
import sys

import panel
import probe

root = pathlib.Path(__file__).resolve().parents[1]
ql = json.loads((root / "skins/Q-Links.json").read_text(encoding="utf-8"))
ids = []
for tab in ql["Screen Mode Q-Links"]["map"]:
    for p in tab["Q-Links"].values():
        if p >= 0 and p not in ids and p != panel.ID["bank"]:       # Bank needs files: tests/probe.cpp files() covers it
            ids.append(p)
exe = root / "build" / "probe.exe"
res = probe.spread(exe, [["--qlinks"] + ids[k::2] for k in range(2)])
text = "".join(t for _, t in res)
print(text, end="")
bad = text.count("LOOK")
print("QLINKS: %d controls, %s" % (len(ids), "all heard" if not bad else "%d to look at" % bad))
sys.exit(1 if bad else 0)
