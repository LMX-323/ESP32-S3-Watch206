"""Compare rendering work for identical ticks and inputs. This is not an FPS test."""
import argparse
import csv
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# First differences of the 12 sequences of device timestamps in PR #5
# (1f1bdb5, docs/motion/hardware-20261229/dma-observations.csv).
# The original file does not contain touch coordinates. Only its gaps are used.
GAPS = {
    "apps": (
        (45, 63, 59, 80, 70, 62, 50),
        (70, 64, 84, 55, 54),
        (64, 55, 59, 58, 51, 11),
    ),
    "apps_back": (
        (23, 76, 65, 65, 66, 79, 47, 39, 31, 28),
        (61, 60, 67, 76, 48, 38, 30, 28),
        (24, 74, 69, 72, 79, 52, 46, 32, 28),
    ),
    "control": (
        (41, 48, 64, 56, 58, 58),
        (41, 46, 72, 49, 55, 57),
        (43, 51, 67, 47, 59, 56, 59),
    ),
    "control_back": (
        (30, 20, 68, 79, 51, 35, 38, 32, 26),
        (30, 20, 20, 20, 60, 55, 72, 40, 35, 30, 30, 25),
        (74, 46, 39, 40, 30),
    ),
}
SCENES = {"apps": 5, "apps_back": 6, "control": 1, "control_back": 2}


def schedules():
    assert sum(len(row) for group in GAPS.values() for row in group) == 90
    assert sum(sum(row) for group in GAPS.values() for row in group) == 4529
    for i in range(5):
        for name, scene in SCENES.items():
            tail = 25 if i < 4 else 33
            steps = [20, 20, 20]   # hold a stationary finger for 60 ms
            if i < 3:
                steps.extend(GAPS[name][i])
            while sum(steps) < 950:
                steps.append(tail)
            yield scene, steps


def measure(exe, folder, reference):
    folder.mkdir()
    env = os.environ.copy()
    env.pop("WATCH206_SIM_NO_ART_CACHE", None)
    env.pop("WATCH206_SIM_NO_COMPOSITOR", None)
    env.pop("WATCH206_SIM_PLANE", None)
    if reference:
        env["WATCH206_SIM_NO_COMPOSITOR"] = "1"
    with (folder / "cadence.txt").open("w", encoding="ascii") as stream:
        for scene, steps in schedules():
            print(scene, len(steps), *steps, file=stream)
    subprocess.run([exe, "--test-slide-work"], cwd=folder, check=True,
                   timeout=45, creationflags=subprocess.CREATE_NO_WINDOW, env=env)
    with (folder / "work.csv").open(newline="", encoding="ascii") as stream:
        return list(csv.DictReader(stream))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build-dir", type=Path, default=ROOT / "build/sim")
    args = ap.parse_args()
    exe = args.build_dir.resolve() / "Watch206.exe"
    out = Path(tempfile.mkdtemp(prefix="slide-work-", dir=ROOT / "build"))
    print(out)
    a, b = [measure(exe, out / k, k == "original") for k in ("original", "compositor")]
    assert len(a) == len(b) == sum(len(seq) for _, seq in schedules())
    for i, (x, y) in enumerate(zip(a, b)):
        for col in ("run", "name", "ms", "pressed", "page", "hash"):
            if x[col] != y[col]:
                raise AssertionError(f"sample {i+1}, {col}: {x} vs {y}")
        assert int(x["reused"]) == 0
        assert int(y["reused"]) + int(y["stored"]) <= int(y["pixels"])
    print(f"{len(a)} matching samples, 12 PR5 cadence and 8 uniform cadence runs")
    print("direction      frames    tasks / frame          pixels / frame        reuse")
    with (out / "summary.csv").open("w", encoding="ascii", newline="") as f:
        w = csv.writer(f)
        w.writerow(["name", "frames_before", "frames_after", "tasks_before", "tasks_after",
                    "pixels_before", "pixels_after", "chunks_before", "chunks_after",
                    "reused_after", "stored_after", "cleared_after"])
        for name in [*SCENES, "total"]:
            def totals(key):
                return [sum(int(row[key]) for row in rows if name == "total" or row["name"] == name)
                        for rows in (a, b)]
            frames, tasks, pixels, chunks = map(totals, ["frames", "tasks", "pixels", "chunks"])
            reused, stored, cleared = [totals(key)[1] for key in ("reused", "stored", "cleared")]
            w.writerow([name, *frames, *tasks, *pixels, *chunks, reused, stored, cleared])
            print(f"{name:13} {frames[0]:3}/{frames[1]:3}    "
                  f"{tasks[0]/frames[0]:5.1f} -> {tasks[1]/frames[1]:5.1f}       "
                  f"{pixels[0]/frames[0]:7.0f} -> {pixels[1]/frames[1]:7.0f}       "
                  f"{reused/pixels[1]:5.1%}")
            # Keep actual fast-path coverage in the test. A bit-perfect fallback
            # alone would pass every pixel comparison without doing less work.
            assert reused > pixels[1] * .40 and tasks[1] < tasks[0] * .60, name
            if name == "total":
                assert pixels[1] <= pixels[0] and chunks[1] <= chunks[0], (pixels, chunks)
    print("PASS")


if __name__ == "__main__":
    main()
