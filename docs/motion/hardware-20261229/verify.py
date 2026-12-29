from pathlib import Path
from collections import defaultdict
import csv
root = Path(__file__).resolve().parent
with (root / "motion-results.csv").open(newline="") as f:
    summary = list(csv.DictReader(f))
with (root / "dma-observations.csv").open(newline="") as f:
    rows = list(csv.DictReader(f))
groups = defaultdict(list)
for r in rows:
    groups[int(r["transition_start_ms"])].append(r)
totals = defaultdict(lambda: [0, 0, 0])
assert len(groups) == len(summary) == 12 and len(rows) == 102
for r in summary:
    x, y, start, end, n = (int(r[k]) for k in ("source","target","start_ms","end_ms","intervals"))
    g = groups[start]
    times = [int(s["ms"]) for s in g]
    dma = [int(s["dma"]) for s in g]
    gaps = [b-a for a,b in zip(times,times[1:])]
    assert (int(g[0]["page"]),int(g[-1]["page"])) == (x,y)
    assert (times[0],times[-1]) == (start,end)
    assert len(gaps) == n and all(v>0 for v in gaps)
    assert all(b-a == 1 for a,b in zip(dma,dma[1:]))
    assert round(1000*n/(end-start),1) == float(r["fps"])
    assert max(gaps) == int(r["max_ms"])
    assert sum(v>33 for v in gaps) == int(r["over_33ms"])
    for key in [(x,y),"total"]:
        a = totals[key]
        a[0] += n; a[1] += end-start; a[2] = max(a[2],max(gaps))
for key,(n,ms,mx) in totals.items():
    print(f"{key}: {n} intervals, {ms} ms, {1000*n/ms:.1f} FPS, max {mx} ms")
assert totals["total"] == [90,4529,84]
print("PASS: all 12 measured transitions verified.")
