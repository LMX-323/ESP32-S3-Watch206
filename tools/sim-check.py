"""Run repeatable Watch206 gesture checks and compare to an optional previous CSV."""
import argparse
import csv
import os
import subprocess
import wave
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run(exe, folder, *args, no_cache=False):
    folder.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    if no_cache:
        env["WATCH206_SIM_NO_ART_CACHE"] = "1"
    subprocess.run([exe, *args], cwd=folder, check=True, timeout=30,
                   creationflags=subprocess.CREATE_NO_WINDOW, env=env)


def read(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream))


def check_timings(folder, mhz):
    rows = read(folder / "summary.csv")
    frames = read(folder / "frames.csv")
    startup = read(folder / "startup.csv")
    assert len(rows) == 8 and all(row["ok"] == "1" for row in rows)
    assert sum(int(row["frames"]) for row in rows) == len(frames)
    for raw in startup + frames:
        f = {k: int(v) for k, v in raw.items()}
        assert f["mhz"] == mhz and f["chunks"]
        # A completely cached strip is copied without a software draw task.
        assert f["tasks"] or f["reused_px"] or f["cleared_px"]
        assert 0 <= f["reused_px"] + f["stored_px"] <= f["pixels"]
        assert f["pixels"] % 4 == 0 and f["pixels"] <= 410 * 38 * f["chunks"]
        bus = f["qspi_us"] - f["setup_us"] * f["chunks"]
        assert 0 <= bus * mhz - 4 * f["pixels"] < f["chunks"] * mhz
        assert max(f["draw_us"], f["qspi_us"]) <= f["frame_us"] <= f["draw_us"] + f["qspi_us"]
    assert any(int(r["pixels"]) == 410 * 502 and int(r["chunks"]) == 14 for r in startup)
    # Startup exercises a full DMA transfer. No frame of the eight swipes
    # should send as much data as the entire display.
    assert all(int(r["pixels"]) < 410 * 502 for r in frames)
    assert any(int(r["root_y"]) < 0 for r in frames)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build-dir", type=Path, default=ROOT / "build/sim")
    ap.add_argument("--compare", type=Path, help="Previous 40 MHz summary.csv using the same profile")
    ap.add_argument("--legacy", action="store_true", help="Also run the original Mono layout tests")
    ap.add_argument("--40-only", dest="only_40", action="store_true", help="Skip the simulated 80 MHz comparison")
    args = ap.parse_args()
    APP = args.build_dir.resolve() / "Watch206.exe"
    work = ROOT / "build/checks" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    print(work, flush=True)
    profiles = [("default", 40), ("repeat", 40)]
    if not args.only_40:
        profiles.append(("fast", 80))
    for name, mhz in profiles:
        run(APP, work / name, "--bench", f"--mhz={mhz}")
        check_timings(work / name, mhz)
        for action in ("open", "close"):
            run(APP, work / name / action, "--bench", f"--mhz={mhz}", f"--{action}-app")
            frames = read(work / name / action / "frames.csv")
            pixels = sum(int(f["pixels"]) for f in frames)
            assert len(frames) >= 6 and pixels < 410 * 502 * 3
            assert all(int(f["pixels"]) < 410 * 502 for f in frames)
            if name == "default":
                print(f'{action} app: {len(frames)} frames, {pixels} pixels, '
                      f'{int(frames[-1]["scene_us"])/1000:.1f} ms')
    for file in ("startup.csv", "frames.csv", "summary.csv", "open/frames.csv", "close/frames.csv"):
        assert (work / "default" / file).read_bytes() == (work / "repeat" / file).read_bytes()
    run(APP, work / "launcher", "--test-launcher")
    run(APP, work / "motion", "--test-motion")
    run(APP, work / "kinetics", "--test-kinetics")
    print((work / "kinetics/kinetics.txt").read_text().splitlines()[-1])
    run(APP, work / "icons", "--test-icons")
    assert (work / "icons/glyph_masks.inc").read_text() == (ROOT / "ui/glyph_masks.inc").read_text()
    for no_cache in (False, True):
        dusk = work / ("no-cache/dusk" if no_cache else "dusk")
        run(APP, dusk, "--test-landscape", no_cache=no_cache)
        assert (dusk / "dusk_rows.inc").read_text() == (ROOT / "ui/dusk_rows.inc").read_text()
    run(APP, work / "no-cache", "--test-kinetics", no_cache=True)
    run(APP, work / "refresh", "--test-refresh")
    run(APP, work / "catch", "--bench", "--catch-apps")
    (work / "empty/sdcard").mkdir(parents=True)
    run(APP, work / "empty", "--test-music-empty")
    card = work / "player/sdcard"
    card.mkdir(parents=True)
    with wave.open(str(card / "Motion.wav"), "wb") as fixture:
        fixture.setparams((1, 2, 44100, 0, "NONE", ""))
        fixture.writeframes(bytes(44100 * 2 * 4))
    run(APP, card.parent, "--test-player-motion")
    run(APP, card.parent, "--bench", "--mhz=40", "--player-trace")
    motion = read(card.parent / "frames.csv")
    assert len({f["scene"] for f in motion}) == 2
    assert all(int(f["pixels"]) < 410 * 502 for f in motion)
    print(f'Player tray: {len(motion)} frames, max render + transfer '
          f'{max(int(f["frame_us"]) for f in motion)/1000:.1f} ms')
    for no_cache in (False, True):
        folder = work / ("no-cache/showcase" if no_cache else "showcase")
        run(APP, folder, "--bench", "--mhz=40", "--showcase", no_cache=no_cache)
        showcase = read(folder / "frames.csv")
        last = (folder / "showcase.txt").read_text().splitlines()[-1]
        assert last.startswith(f"{len(showcase)} frames, duration ")
        assert all(int(a["scene_us"]) < int(b["scene_us"]) for a, b in zip(showcase, showcase[1:]))
        print(f'Showcase{" without art cache" if no_cache else ""}: {len(showcase)} frames, '
              f'max render + transfer {max(int(f["frame_us"]) for f in showcase)/1000:.1f} ms')
    for op in ("move", "restore"):
        run(APP, work / "layout", "--test-music-" + op)
    if args.legacy:
        run(APP.with_name("Watch206Legacy.exe"), work / "legacy-motion", "--test-motion")
        for op in ("--test-mono", "--test-mono-restart"):
            run(APP.with_name("Watch206Legacy.exe"), work / "legacy", op)
    before = {r["name"]: r for r in read(args.compare)} if args.compare else {}
    print("40 MHz            FPS    P95 ms    max ms    >33ms    change (P95 / max ms)")
    for row in read(work / "default/summary.csv"):
        old = before.get(row["name"])
        delta = ""
        if old:
            delta = " / ".join(f"{(int(row[k])-int(old[k]))/1000:+.2f}" for k in ("p95_us", "max_us"))
        print(f'{row["name"]:14s} {float(row["fps"]):6.1f} {int(row["p95_us"])/1000:9.2f}'
              f' {int(row["max_us"])/1000:9.2f} {row["over_33ms"]:8s}  {delta}')
    print("PASS")


if __name__ == "__main__":
    main()
