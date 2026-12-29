"""Compare fixed-tick Watch206 panel output with a separately built 3bf2806.

python tools/sim-oracle.py --after build/sim/Watch206.exe
Use --before PATH to reuse the printed reference executable with the same fixture.
"""
import argparse
import csv
import os
import shutil
import subprocess
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REV = "3bf28066b657bb7ec96ed2e25b497aaf6966ed37"
MODE = "--test-motion-oracle"


def reference(work):
    """Only transplant the fixture and its two entry lines into the frozen tree."""
    archive = work / "reference.zip"
    subprocess.run(["git", "archive", "--format=zip", "-o", archive, REV, "sim", "ui",
                    "music", "mcpwatch", "idf/main/motion", "tools/sim-build.ps1"],
                   cwd=ROOT, check=True)
    src = work / "reference"
    with zipfile.ZipFile(archive) as bundle:
        bundle.extractall(src)
    shutil.copyfile(ROOT / "sim/motion_oracle.inc", src / "sim/motion_oracle.inc")
    desktop = src / "sim/desktop.c"
    original = desktop.read_text(encoding="utf-8")
    for anchor, insertion in [
        ('#include "showcase.inc"', '#include "motion_oracle.inc"'),
        ('    if(strstr(args,"--test")){',
         '    if(!strncmp(args,"--test-motion-oracle",20))return motion_oracle(args);'),
    ]:
        if original.count(anchor) != 1:
            raise ValueError(f"Unexpected simulator source at {REV}")
        original = original.replace(anchor, insertion + "\n" + anchor)
    desktop.write_text(original, encoding="utf-8")
    # The original build script verifies this archive against its pinned SHA-256.
    lvgl = ROOT / "local/lvgl-idf.zip"
    if lvgl.exists():
        (src / "local").mkdir()
        shutil.copyfile(lvgl, src / "local/lvgl-idf.zip")
    shell = shutil.which("pwsh.exe") or "powershell.exe"
    with (work / "reference-build.log").open("wb") as log:
        subprocess.run([shell, "-NoProfile", "-ExecutionPolicy", "Bypass",
                        "-File", src / "tools/sim-build.ps1"], cwd=src, check=True,
                       stdout=log, stderr=subprocess.STDOUT)
    return src / "build/sim/Watch206.exe"


def replay(exe, directory, mode, capture=None):
    directory.mkdir()
    env = os.environ.copy()
    env.pop("WATCH206_SIM_NO_COMPOSITOR", None)
    env.pop("WATCH206_SIM_PLANE", None)
    if mode in ("home", "panel"):
        env["WATCH206_SIM_PLANE"] = mode
    if mode == "no-cache":
        env["WATCH206_SIM_NO_ART_CACHE"] = "1"
    else:
        env.pop("WATCH206_SIM_NO_ART_CACHE", None)
    arg = MODE if capture is None else f"{MODE}={capture}"
    subprocess.run([exe, arg], cwd=directory, env=env, check=True,
                   creationflags=subprocess.CREATE_NO_WINDOW, timeout=90)
    with (directory / "oracle.csv").open(encoding="ascii", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if (len(rows) < 100 or len({r["pixels"] for r in rows}) < 100 or
            {int(r["face"]) for r in rows} != set(range(6)) or
            any(int(r["index"]) != n for n, r in enumerate(rows, start=1))):
        raise ValueError(f"Incomplete or static replay in {directory}")
    return rows


def compare(before, after, dest):
    dest.mkdir()
    a = replay(before, dest / "before", dest.name)
    b = replay(after, dest / "after", dest.name)
    if len(a) != len(b):
        raise ValueError(f"Sample count changed: {len(a)} vs {len(b)}")
    mismatches = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
    if mismatches:
        i = mismatches[0]
        print(f"{len(mismatches)} different samples. First mismatches (1-based):",
              [j + 1 for j in mismatches[:12]])
        for label, rows, exe in [("before", a, before), ("after", b, after)]:
            folder = dest / f"{label}-capture"
            print(label, rows[i])
            repeat = replay(exe, folder, dest.name, i + 1)
            if repeat[i] != rows[i] or not (folder / "oracle.png").is_file():
                raise ValueError(f"Could not reproduce sample {i + 1} in {folder}")
        raise ValueError(f"See {dest} for the two PNGs and complete traces")
    changed = sum(x["pixels"] != y["pixels"] for x, y in zip(a, a[1:]))
    print(f"PASS {dest.name}: {len(a)} matching samples, {changed} panel changes, "
          f"{a[-1]['tick_ms']} ms of simulated time")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, help="Prebuilt frozen reference with this fixture")
    parser.add_argument("--after", type=Path, required=True, help="Candidate Watch206.exe")
    parser.add_argument("--no-cache", action="store_true", help="Also compare one-plane and uncached fallbacks")
    args = parser.parse_args()
    after = args.after.resolve(strict=True)
    (ROOT / "build").mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="oracle-", dir=ROOT / "build"))
    print("Traces and build log:", work, flush=True)
    before = args.before.resolve(strict=True) if args.before else reference(work)
    if before.samefile(after):
        parser.error("The reference and candidate must be separate builds")
    print("Reference:", before, flush=True)
    compare(before, after, work / "default")
    if args.no_cache:
        for mode in ("home", "panel", "no-cache"):
            compare(before, after, work / mode)


if __name__ == "__main__":
    main()
