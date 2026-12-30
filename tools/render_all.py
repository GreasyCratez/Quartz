"""Every plate, one Blender run each: python tools/render_all.py   (through briefs/rack-wave/heavy.py blender)"""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import panel_geom as G  # noqa: E402

BLENDER = r"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe"
root = Path(__file__).resolve().parents[1]
jobs = []
for page in G.PAGES:
    jobs.append((page, False))
    if G.keys(page):
        jobs.append((page, True))
draft = ["--draft"] if "--draft" in sys.argv else []        # quick look: fewer samples, written over the plates
only = [a.lower() for a in sys.argv[1:] if a != "--draft"]
jobs = [j for j in jobs if not only or G.slug(j[0]) in only]
for page, lit in jobs:
    r = subprocess.run([BLENDER, "-b", "-P", str(root / "tools/render_plates.py"), "--", "--page", G.slug(page)] + (["--lit"] if lit else []) + draft,
                       capture_output=True, text=True, errors="replace")
    name = "plate%s_%s.png" % ("lit" if lit else "", G.slug(page))
    print(name, "ok" if "Saved:" in r.stdout and "Traceback" not in r.stdout + r.stderr else "FAILED\n" + (r.stdout + r.stderr)[-2000:], flush=True)
