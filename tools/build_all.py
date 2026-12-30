"""Builds and checks everything: python tools/build_all.py

contract -> bank -> probe (2 at a time) -> native build -> skin -> logo check -> tile and icon -> full SDK build (arm32 + arm64,
validator) -> host_sim, preset report, UI previews, Q-Link check, demos. Blender is not needed: the baked panels are in
tools/chassis/ (python tools/panel_paint.py, then tools/render_all.py). Volumes: python tools/level.py, then tools/bank.py.
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
os.chdir(root)
sdk = Path(os.environ.get("MPC_SDK", root.parents[1])).resolve()
hand = Path(os.environ.get("GC_HANDBOOK", sdk / "plugins/GreasyCratez-Handbook"))
py = sys.executable
os.environ.setdefault("PYTHONIOENCODING", "utf-8")
heavy = sdk / "briefs/rack-wave/heavy.py"


def run(*args, log=None, queue=True):
    cmd = [str(a) for a in args]
    if queue and heavy.exists():
        cmd = [py, str(heavy), "build"] + cmd
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = r.stdout.decode(errors="replace")
    print("> " + " ".join(Path(str(a)).name for a in args) + "\n" + out, flush=True)
    if log:
        Path("build/" + log).write_text(out, encoding="utf-8")
    r.check_returncode()
    return out


def main():
    ext = ".exe" if os.name == "nt" else ""
    dll = "build/native/quartz." + ("dll" if ext else "dylib" if sys.platform == "darwin" else "so")
    Path("build/tmp").mkdir(parents=True, exist_ok=True)
    run(py, "tools/panel.py", queue=False)
    run(py, "tools/bank.py", queue=False)
    run(py, "tools/probe.py", log="probe.log")
    shutil.rmtree("skins", ignore_errors=True)
    run(py, sdk / "tools/build.py", root, "--target", "native", log="native.log")
    dump = run(root / "build" / ("probe" + ext), "--dump", "2", queue=False)
    Path("build/demo.tsv").write_text("\n".join(l for l in dump.splitlines() if "\t" in l) + "\n", encoding="utf-8")     # what the previews show
    run(py, "tools/make_skin.py", "build/params.json", "skins", "--preview", "docs/skin-preview", log="skin.log", queue=False)
    run(py, hand / "tools/logo_check.py", root, log="logo.log", queue=False)
    run(py, sdk / "tools/make_tile.py", root, "--background", "build/tile_art.png", "--font", "tools/fonts/TitilliumWeb-Black.ttf", "--dim", "0.12",
        "--blur", "0", "--accent", "ff54e8ba", "--preview", "build/grid.png", queue=False)
    run(py, sdk / "tools/build.py", root, log="sdk.log")
    run(sdk / ".sdk-tools" / ("host_sim" + ext), dll, "test", "--wav", "build/test.wav", log="host.log")
    run(sdk / ".sdk-tools" / ("preset_report_check" + ext), dll, log="preset.log")
    run(py, sdk / "tools/preview_ui.py", root, log="preview.log")
    run(py, sdk / "briefs/rack-wave/qlink_check.py", root, "--layout", log="qlink.log")
    run(py, "tools/qlinks.py", log="qlinks.log")
    Path("build/demos").mkdir(parents=True, exist_ok=True)
    run(root / "build" / ("probe" + ext), "--wav", "build/demos", log="demos.log", queue=False)
    print("Quartz: build and checks complete.")


if __name__ == "__main__":
    main()
