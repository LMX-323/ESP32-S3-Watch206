"""Record a silent Watch206 preview at the simulator's actual flush timestamps."""
import argparse
import csv
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def ffmpeg_path():
    binary = shutil.which("ffmpeg")
    if binary:
        return binary
    try:
        from imageio_ffmpeg import get_ffmpeg_exe
    except ImportError:
        raise SystemExit("Pass --ffmpeg <path> or install FFmpeg.")
    return get_ffmpeg_exe()


def timeline(folder):
    log = (folder / "showcase.txt").read_text(encoding="utf-8")
    last = re.search(r"(\d+) frames, duration (\d+) us", log)
    if "FAIL" in log or not last:
        raise ValueError("Incomplete showcase")
    count, end = map(int, last.groups())
    with (folder / "frames.csv").open(encoding="utf-8", newline="") as stream:
        times = [0] + [int(row["scene_us"]) for row in csv.DictReader(stream)]
    if len(times) != count + 1 or any(b <= a for a, b in zip(times, times[1:] + [end])):
        raise ValueError("Missing or unordered display timestamps")
    if {p.name for p in folder.glob("frame-*.png")} != {f"frame-{t}.png" for t in times}:
        raise ValueError("PNG captures do not match the CSV. Use an empty directory.")
    return times, end


def encode(folder, scratch, output, ffmpeg):
    times, end = timeline(folder)
    manifest = scratch / "frames.ffconcat"
    with manifest.open("w", encoding="utf-8", newline="\n") as stream:
        stream.write("ffconcat version 1.0\n")
        # Repeat the final image only to delimit the last hold.
        for t, stop in zip(times + times[-1:], times[1:] + [end, None]):
            name = (folder / f"frame-{t}.png").as_posix().replace("'", "'\\''")
            stream.write(f"file '{name}'\noption framerate 1000\n")
            if stop is not None:
                stream.write(f"duration {(stop-t)/1_000_000:.6f}\n")
    movie = scratch / "preview.mp4"
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error",
                    "-f", "concat", "-safe", "0", "-i", manifest, "-an",
                    "-fps_mode", "vfr", "-enc_time_base", "1:1000", "-video_track_timescale", "1000000",
                    "-c:v", "libx264", "-crf", "13", "-preset", "slow", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", movie], check=True, timeout=180)
    decoded = subprocess.run([ffmpeg, "-hide_banner", "-nostats", "-xerror", "-i", movie,
                              "-vf", "settb=1/1000000,showinfo", "-f", "null", "-"],
                             check=True, stderr=subprocess.PIPE, timeout=60)
    actual = [int(x) for x in re.findall(rb"\bn:\s*\d+\s+pts:\s*(-?\d+)", decoded.stderr)]
    expected = times + [end]
    if len(actual) != len(expected):
        raise ValueError(f"Decoded {len(actual)} frames, expected {len(expected)}")
    error = max(abs(a-b) for a, b in zip(actual, expected))
    if error > 1000:
        raise ValueError(f"Video timing drift {error} us")
    output.parent.mkdir(exist_ok=True, parents=True)
    shutil.copyfile(movie, output)
    print(f"{output}  {end/1e6:.3f} s, {len(times)} source images, max timestamp error {error} us")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/sim")
    parser.add_argument("--from-dir", type=Path, help="Use a previous --showcase --capture-apps run")
    parser.add_argument("--output", type=Path, help="Save as MP4 (default <build-dir>/Watch206-Motion.mp4)")
    parser.add_argument("--ffmpeg", type=Path, help="FFmpeg executable with libx264")
    args = parser.parse_args()
    build = args.build_dir.resolve()
    output = args.output or build / "Watch206-Motion.mp4"
    if output.suffix.lower() != ".mp4":
        parser.error("--output must end in .mp4")
    binary = args.ffmpeg or ffmpeg_path()
    with tempfile.TemporaryDirectory(prefix="watch206-") as temp:
        folder = Path(temp)
        if args.from_dir:
            folder = args.from_dir.resolve()
        else:
            subprocess.run([build / "Watch206.exe", "--bench", "--mhz=40",
                            "--showcase", "--capture-apps"], cwd=folder, check=True,
                           creationflags=subprocess.CREATE_NO_WINDOW, timeout=90)
        encode(folder, Path(temp), output, binary)


if __name__ == "__main__":
    main()
