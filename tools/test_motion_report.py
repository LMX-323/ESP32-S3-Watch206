"""Offline checks for motion-report.py. All timestamps below are synthetic."""
import csv
import importlib.util
import io
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from tempfile import TemporaryDirectory

spec = importlib.util.spec_from_file_location("motion", Path(__file__).with_name("motion-report.py"))
motion = importlib.util.module_from_spec(spec)
spec.loader.exec_module(motion)


def log(step=20_000, compositor=1):
    lines = ["WATCH206-MOTION/1 3"]
    for key in range(1, 13):
        src, dst = list(motion.ROUTES.values())[(key-1) % 4]
        times = [30_000, *range(60_000, 480_001, step), 800_000]
        for t in times:
            # Timestamps during the initial hold and after landing stay in the log.
            lines.append(f"!{key} TRACE {t-5000} {t-3000} {t-500} {t} 16000 2 200 "
                         f"{src if t < 480_000 else dst} {12000*compositor}")
        lines.append(f"!{key} OK {src} {dst} 420000 {len(times)} {compositor} 40000000 38 4 0")
    return "\n".join(lines)


class ReportTests(unittest.TestCase):
    def test_complete(self):
        with TemporaryDirectory() as tmp, redirect_stdout(io.StringIO()):
            path = Path(tmp) / "fixture.log"
            path.write_text(log(), encoding="ascii")
            self.assertTrue(motion.report(path))
            with path.with_suffix(".summary.csv").open() as src:
                rows = list(csv.DictReader(src))
            self.assertEqual(len(rows), 12+4+1)
            self.assertEqual(rows[-1]["intervals"], str(21*12))
            self.assertEqual(rows[-1]["fps"], "50.000")
            self.assertEqual(rows[-1]["pr5_fps"], "19.872")
            self.assertEqual(rows[-1]["p95_us"], "20000")
            self.assertEqual(rows[-1]["reuse_pct"], "75.00")
            self.assertEqual(rows[-1]["mean_wait_us"], "200")
            self.assertEqual(rows[-1]["mean_first_flush_us"], "2000")
            self.assertEqual(rows[-1]["mean_tail_us"], "500")
            self.assertEqual(rows[-1]["pass_40"], "True")
            with path.with_suffix(".frames.csv").open() as src:
                raw = list(csv.DictReader(src))
            self.assertEqual(len(raw), 24*12)
            self.assertEqual(raw[0]["interval_us"], "0")
            self.assertEqual(raw[-1]["interval_us"], "0")
            path.write_text(log(60_000), encoding="ascii")
            self.assertFalse(motion.report(path))

    def test_pair(self):
        with TemporaryDirectory() as tmp, redirect_stdout(io.StringIO()):
            a, b = Path(tmp) / "a.log", Path(tmp) / "b.log"
            a.write_text(log(60_000, 0), encoding="ascii")
            b.write_text(log(), encoding="ascii")
            self.assertTrue(motion.report(b, a))
            with b.with_suffix(".ab.csv").open() as src:
                rows = list(csv.DictReader(src))
            self.assertEqual(len(rows), 5)
            self.assertEqual(rows[-1]["delta_fps"], "+33.333")
            with self.assertRaises(ValueError):
                motion.report(a, b)
            a.write_text(log(60_000, 0).replace("38 4 0", "38 4 1"), encoding="ascii")
            with self.assertRaises(ValueError):
                motion.report(b, a)

    def test_interrupted(self):
        data = log()
        for bad in (data.split("!9 ")[0], data+"\n!13 OK 0 4 420000 24",
                    data.replace("!1 OK", "!1 ERR TOUCH", 1),
                    data.replace("!1 TRACE", "!2 TRACE", 1),
                    data.replace("0 4 420000 24", "0 8 420000 24", 1),
                    data.replace("0 4 420000 24", "0 4 950000 24", 1),
                    data.replace("420000 24", "420000 23", 1),
                    data.replace("16000 2 200 0", "16000 2 200 4", 1),
                    data.replace("16000 2 200 0", "16000 2 5200 0", 1),
                    data.replace("200 0 12000", "200 0 16001", 1),
                    data.replace("38 4 0", "38 4 1", 1),
                    data.replace("1 40000000", "0 40000000", 1),
                    data.replace("59500 60000", "59500 50000", 1)):
            with self.assertRaises(ValueError):
                motion.parse(bad)

    def test_stall_and_percentile(self):
        frames = [motion.Frame(t-6000, t-5000, t-500, t, 1000, 1, 0, 4 if t == 445000 else 0, 0)
                  for t in [60000, 90000, 120000, 320000, 350000, 380000, 410000, 445000]]
        gaps = motion.intervals(frames, "apps", 420000)
        self.assertEqual(gaps[3], 200000)
        self.assertTrue(motion.stats("apps", [33333] * 6)["pass_30"])
        self.assertFalse(motion.stats("apps", [33334] * 6)["pass_30"])
        self.assertFalse(motion.stats("control", [15000]*18 + [60000]*2)["pass_30"])
        self.assertTrue(motion.stats("control", [15000]*19 + [60000])["pass_30"])
        self.assertTrue(motion.stats("apps", [25000]*6)["pass_40"])
        self.assertFalse(motion.stats("apps", [25001]*6)["pass_40"])


if __name__ == "__main__":
    unittest.main()
