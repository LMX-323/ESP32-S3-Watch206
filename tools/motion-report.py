"""Validate a USB motion-capture log and report DMA frame pacing (Python 3.9+)."""
import argparse
import csv
import re
from pathlib import Path
from typing import NamedTuple

# PR #5, dma-observations.csv at 1f1bdb5. Values are (intervals, elapsed ms).
ROUTES = {"apps": (0, 4), "apps_back": (4, 0), "control": (0, 8), "control_back": (8, 0)}
BASE = {"apps": (18, 1054), "apps_back": (27, 1403), "control": (19, 1027),
        "control_back": (26, 1045), "total": (90, 4529)}


class Frame(NamedTuple):
    start_us: int
    first_flush_us: int
    last_flush_us: int
    done_us: int
    pixels: int
    chunks: int
    wait_us: int
    page: int
    reused: int


class Profile(NamedTuple):
    compositor: int
    qspi_hz: int
    dma_rows: int
    face: int
    saver: int


def intervals(rows, name, release):
    """Keep raw rows, mark exactly which completion gaps enter the score."""
    src, dst = ROUTES[name]
    gaps = [0] * len(rows)
    seen = landed = False
    for i, frame in enumerate(rows):
        start, first, last, done, pixels, chunks, wait, page, reused = frame
        if (not 0 <= start <= first <= last <= done <= 1_100_000 or wait > last-start
                or not 0 < chunks <= pixels or not 0 <= reused <= pixels or page not in (src, dst)
                or (landed and page != dst) or (page == dst and last < release)):
            raise ValueError(f"bad frame {i+1}: {frame}")
        if i and (first < rows[i-1].done_us or done <= rows[i-1].done_us):
            raise ValueError(f"out-of-order DMA timestamps at frame {i+1}")
        if done >= 60_000 and not landed:
            if seen:
                gaps[i] = done - rows[i-1].done_us
            seen = True
        # slide_done publishes the destination. Ignore subsequent idle ticks.
        landed = page == dst
    if rows[-1].done_us < release or sum(bool(v) for v in gaps) < 5:
        raise ValueError("insufficient frames or no completion after release")
    return gaps


def parse(log):
    lines = iter(log.splitlines())
    header = re.fullmatch(r"WATCH206-MOTION/1 ([0-9]+)", next(lines, ""))
    if not header or not 3 <= int(header[1]) <= 12:
        raise ValueError("expected WATCH206-MOTION/1 and 3..12 rounds")
    runs, profile = [], None
    for turn in range(1, int(header[1])+1):
        for name, direction in ROUTES.items():
            key, rows = len(runs)+1, []
            for line in lines:
                match = re.fullmatch(rf"!{key} (TRACE|OK) ([0-9]+(?: [0-9]+)*)", line)
                if not match:
                    raise ValueError(f"unexpected reply at test {key}: {line[:96]}")
                args = list(map(int, match[2].split()))
                if match[1] == "TRACE":
                    if len(args) != len(Frame._fields) or len(rows) >= 96:
                        raise ValueError(f"bad TRACE at test {key}")
                    rows.append(Frame(*args))
                    continue
                if (len(args) != 9 or tuple(args[:2]) != direction or not 420_000 <= args[2] < 950_000
                        or args[3] != len(rows) or not rows):
                    raise ValueError(f"wrong page, timing or count at test {key}: {line}")
                current = Profile(*args[4:])
                if (current.compositor not in (0, 1) or current.saver not in (0, 1)
                        or current.qspi_hz not in (40000000, 60000000, 80000000)
                        or current.dma_rows not in (20, 32, 36, 38, 40, 48, 60)
                        or (not current.compositor and any(row.reused for row in rows))
                        or (profile and current != profile)):
                    raise ValueError(f"inconsistent profile at test {key}: {current}")
                profile = current
                runs.append((turn, name, args[2], rows, intervals(rows, name, args[2])))
                break
            else:
                raise ValueError(f"missing test {key} or missing OK")
    if next(lines, None) is not None:
        raise ValueError("extra data after last OK")
    return profile, runs


def stats(name, values, turn="all"):
    v = sorted(values)
    n, us = len(v), sum(v)
    p95 = v[(95*n-1)//100]
    fps = 1_000_000*n/us
    previous, ms = BASE[name]
    baseline = 1000*previous/ms
    return dict(direction=name, round=turn, intervals=n, elapsed_us=us, fps=f"{fps:.3f}",
                p95_us=p95, max_us=v[-1], over_33ms=sum(x*30 > 1_000_000 for x in v),
                pr5_fps=f"{baseline:.3f}", delta_fps=f"{fps-baseline:+.3f}",
                pass_30=us*30 <= n*1_000_000 and p95*30 <= 1_000_000,
                pass_40=us*40 <= n*1_000_000 and p95*40 <= 1_000_000)


def diagnostics(frames):
    """Use the end frame of each scored interval. Do not sum overlapping phases."""
    n = len(frames)
    pixels = sum(f.pixels for f in frames)
    return dict(pixels_per_frame=f"{pixels/n:.1f}",
                chunks_per_frame=f"{sum(f.chunks for f in frames)/n:.2f}",
                reuse_pct=f"{100 * sum(f.reused for f in frames)/pixels:.2f}",
                mean_first_flush_us=round(sum(f.first_flush_us-f.start_us for f in frames)/n),
                mean_wait_us=round(sum(f.wait_us for f in frames)/n),
                mean_tail_us=round(sum(f.done_us-f.last_flush_us for f in frames)/n))


def compare(reference, profile, runs, path):
    before, control = parse(reference.read_text(encoding="ascii"))
    if (before.compositor or not profile.compositor or before[1:] != profile[1:]
            or len(control) != len(runs)):
        raise ValueError("expected native A and compositor B with matching settings and rounds")
    with path.with_suffix(".ab.csv").open("w", newline="", encoding="ascii") as out:
        writer = csv.writer(out)
        writer.writerow(["direction", "a_fps", "b_fps", "delta_fps", "a_p95_us", "b_p95_us",
                         "a_max_us", "b_max_us", "b_pass_30", "b_pass_40"])
        for name in [*ROUTES, "total"]:
            a, b = [stats(name, [v for _, route, _, _, gaps in group
                                 if route == name or name == "total" for v in gaps if v])
                    for group in (control, runs)]
            delta = float(b["fps"]) - float(a["fps"])
            writer.writerow([name, a["fps"], b["fps"], f"{delta:+.3f}", a["p95_us"], b["p95_us"],
                             a["max_us"], b["max_us"], b["pass_30"], b["pass_40"]])
            print(f"{name:13} A {a['fps']:>6}  B {b['fps']:>6}  {delta:+7.3f} FPS")


def report(path, reference=None):
    profile, runs = parse(path.read_text(encoding="ascii"))
    print("B compositor" if profile.compositor else "A native", profile)
    if reference:
        compare(reference, profile, runs, path)
    metrics = []
    pooled = {name: [] for name in ROUTES}
    scored = {name: [] for name in ROUTES}
    with path.with_suffix(".frames.csv").open("w", newline="", encoding="ascii") as out:
        writer = csv.writer(out)
        writer.writerow(["round", "direction", "release_us", *Frame._fields, "interval_us"])
        for turn, name, release, rows, gaps in runs:
            values = [x for x in gaps if x]
            frames = [row for row, gap in zip(rows, gaps) if gap]
            pooled[name].extend(values)
            scored[name].extend(frames)
            metrics.append({**stats(name, values, turn), **diagnostics(frames)})
            for row, gap in zip(rows, gaps):
                writer.writerow([turn, name, release, *row, gap])
    pooled["total"] = [x for values in pooled.values() for x in values]
    scored["total"] = [f for frames in scored.values() for f in frames]
    totals = [{**stats(name, values), **diagnostics(scored[name])} for name, values in pooled.items()]
    with path.with_suffix(".summary.csv").open("w", newline="", encoding="ascii") as out:
        writer = csv.DictWriter(out, fieldnames=[*totals[0], *Profile._fields])
        writer.writeheader()
        writer.writerows({**row, **profile._asdict()} for row in metrics + totals)
    print("direction       FPS    PR5     delta  p95 ms  max ms  >33.33ms   reuse  wait ms")
    for row in totals:
        print(f"{row['direction']:13} {row['fps']:>6} {row['pr5_fps']:>6} {row['delta_fps']:>8} "
              f"{row['p95_us']/1000:7.2f} {row['max_us']/1000:7.2f} "
              f"{row['over_33ms']:>5}/{row['intervals']:<4}  {row['reuse_pct']:>6}% "
              f"{row['mean_wait_us']/1000:7.2f}")
    passed = all(row["pass_30"] for row in totals)
    if profile.compositor and any(float(row["reuse_pct"]) == 0 for row in totals):
        print("WARNING: no compositor hits in at least one direction. Check PSRAM and the active view.")
    print(("PASS" if passed else "FAIL") + " pooled by direction: FPS >= 30 and P95 <= 33.33 ms")
    print(("PASS" if all(row["pass_40"] for row in totals) else "MISS") +
          " stretch goal by direction: FPS >= 40 and P95 <= 25 ms")
    return passed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--reference", type=Path, help="Compare this B capture against native A")
    args = parser.parse_args()
    try:
        raise SystemExit(0 if report(args.log, args.reference) else 1)
    except (OSError, ValueError) as e:
        parser.error(str(e))
