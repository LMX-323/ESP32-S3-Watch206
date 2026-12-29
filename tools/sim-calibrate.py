"""Fit the Watch206 40 MHz model against repeated USB FRAMETEST swipes."""
import argparse
import csv
import math
import re
import statistics
import subprocess
import tempfile
from pathlib import Path

EXE = Path(__file__).resolve().parents[1] / "build/sim/Watch206.exe"
DIRECTIONS = ((0, 8), (8, 0))


def measurements(log):
    pending = {}
    groups = {pair: [] for pair in DIRECTIONS}
    for line in log.splitlines():
        match = re.fullmatch(r"!(\d+) (FRAME|OK|ERR) (.*)", line.strip())
        if not match:
            continue
        key, kind, payload = match.groups()
        if kind == "FRAME":
            pending.setdefault(key, []).append(int(payload))
            continue
        times = pending.pop(key, [])
        if kind == "ERR" or not times:
            raise ValueError(f"Invalid or missing trace at {line}")
        src, dst, release, count = map(int, payload.split())
        dt = [b - a for a, b in zip(times, times[1:]) if a >= 60000]
        if ((src, dst) not in groups or count != len(times) or not 420000 <= release < 950000
                or len(dt) < 5 or times[0] < 0 or times[-1] > 1100000
                or any(b <= a for a, b in zip(times, times[1:]))):
            raise ValueError(f"Incomplete or invalid trace at {line}")
        dt.sort()
        groups[src, dst].append((dt[(len(dt)-1)//2], dt[math.ceil(.95*len(dt))-1], count))
    if pending or min(map(len, groups.values())) < 3:
        raise ValueError("Need at least 3 complete FRAMETEST runs per direction.")
    # Hold the last capture of each direction out of the parameter search.
    train, check = [], []
    for rows in groups.values():
        train.extend(map(statistics.median, zip(*rows[:-1])))
        check.extend(rows[-1])
    return train, check


def predict(exe, work, cpu, setup):
    proc = subprocess.run([exe, "--bench", "--pair", "--mhz=40",
                           f"--cpu={cpu}", f"--setup={setup}"],
                          cwd=work, timeout=8, creationflags=subprocess.CREATE_NO_WINDOW)
    if proc.returncode:
        return None
    with (work / "summary.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != 2 or any(row["ok"] != "1" for row in rows):
        return None
    return [int(row[k]) for row in rows for k in ("p50_us", "p95_us", "frames")]


def fit(exe, train):
    # Prefer a smaller change from the initial estimate where CPU and bus
    # parameters cannot be uniquely separated from completion times alone.
    ranked = {}
    with tempfile.TemporaryDirectory(dir=exe.parent) as temp:
        def evaluate(cpu, setup):
            if (cpu, setup) in ranked or not 100 <= cpu <= 5000 or not 0 <= setup <= 1000:
                return
            pred = predict(exe, Path(temp), cpu, setup)
            if pred:
                loss = sum(abs(a/b - 1) for a, b in zip(pred, train))
                penalty = .005*(abs(cpu-1000)/1000 + abs(setup-185)/185)
                ranked[cpu, setup] = loss + penalty, pred

        for cpu in (500, 1000, 1500, 2000, 2500, 3000, 4000, 5000):
            for setup in (0, 90, 185, 300, 500, 800):
                evaluate(cpu, setup)
        if not ranked:
            raise RuntimeError("No valid simulated swipe. Rebuild the simulator and check --bench.")
        for dc, ds in ((250, 55), (100, 20), (50, 10)):
            c, s = min(ranked, key=ranked.get)
            for i in range(-2, 3):
                for j in range(-2, 3):
                    evaluate(c+i*dc, s+j*ds)
        best = min(ranked, key=ranked.get)
        return best, ranked[best][1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--exe", type=Path, default=EXE)
    parser.add_argument("--apply", action="store_true", help="Write Watch206.ini on a passing check")
    args = parser.parse_args()
    exe = args.exe.resolve(strict=True)
    train, check = measurements(args.log.read_text(encoding="utf-8-sig"))
    (cpu, setup), pred = fit(exe, train)
    print(f"40 MHz / cpu_permille={cpu} / setup_us={setup}")
    print("direction       metric     watch    model  error")
    errors = []
    for i, (p, t) in enumerate(zip(pred, check)):
        delta = p/t - 1
        errors.append(abs(delta))
        label = ("control", "control_back")[i//3]
        metric = ("p50_us", "p95_us", "frames")[i%3]
        print(f"{label:14s} {metric:8s} {t:8d} {p:8d} {delta:+6.1%}")
    if max(errors) > .10:
        raise SystemExit("Held-out error exceeds 10%. No profile written.")
    if args.apply:
        out = exe.with_suffix(".ini")
        out.write_text(f"[timing]\ncpu_permille={cpu}\nsetup_us={setup}\nfitted=1\n", encoding="ascii")
        print(f"Saved {out}. Restart Watch206.")
    else:
        print("Dry run. Use --apply to save this fit.")


if __name__ == "__main__":
    main()
