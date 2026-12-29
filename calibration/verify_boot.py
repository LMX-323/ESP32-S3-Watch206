"""Collect only CodeTalky startup milestones, excluding personal data."""
from pathlib import Path
from datetime import datetime
import argparse
import re
import sys
import time

PATTERNS = {
    "project": r"Project name:\s*([A-Za-z0-9_.-]+)",
    "elf": r"ELF file SHA256:\s*([0-9a-fA-F]{8,16})",
    "version_slot": r"\bfirmware ([0-9a-f]{10}) in (ota_[01])",
    "power": r"rails on, USB to debug port, touch reset done",
    "battery": r"fuel gauge: (\d+%)",
    "touch": r"touch controller found",
    "wifi_saved": r"(\d+) saved Wi-Fi network",
    "ui_ready": r"UI up, firmware ([0-9a-f]{10})",
    "network": r"net: got \d+\.",
    "display": r"epd: .*px changed, busy (\d+) ms, total (\d+) ms",
    "grey": r"epd: grey: .*busy (\d+) ms",
    "desktop_link": r"net: link \d+ up",
    "bad_boot": r"Guru Meditation|assert failed:|abort\(\)|panic'ed|refresh failed|no touch controller",
    "downloader": r"waiting for download",
    "updating": r"ota: (?:downloading|new firmware:)",
}


def listen(name, seconds, expected, output):
    import serial
    from serial.tools.list_ports import comports
    start = time.monotonic()
    port = None
    found, log = set(), []
    while time.monotonic()-start < seconds:
        try:
            if not port:
                ok = any(p.device.upper() == name and (p.vid, p.pid) == (0x303a, 0x1001)
                         and re.sub("[:-]", "", p.serial_number or "").lower() == expected.hex()
                         for p in comports())
                if not ok:
                    time.sleep(.15)
                    continue
                conn = serial.Serial(baudrate=115200, timeout=.15)
                conn.port, conn.dtr, conn.rts = name, False, False
                conn.open()
                port = conn
            line = port.readline(512).decode("utf-8", errors="ignore")
            for key, pat in PATTERNS.items():
                match = re.search(pat, line)
                if match:
                    record = f"{time.monotonic()-start:.2f}s {key} " + " ".join(match.groups())
                    log.append(record.strip())
                    print(log[-1], flush=True)
                    if key != "project" or match.group(1).lower() == "codetalky":
                        found.add(key)
        except OSError:
            if port:
                port.close()
                port = None
            time.sleep(.12)
    if port:
        port.close()
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    filename = output / f"boot-{stamp}.txt"
    filename.write_text("\n".join(log) + "\n", encoding="ascii")
    print("Filtered boot events:", filename, flush=True)
    return found


if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import reader
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("port", type=str.upper)
    cli.add_argument("--seconds", type=int, default=14)
    cli.add_argument("--measure", action="store_true", help="Run the matched reader's RAM test first")
    args = cli.parse_args()
    if not args.measure:
        listen(args.port, args.seconds, reader.reader_mac(reader.RECORD), reader.OUT)
    else:
        reader.main(["run", "--port", args.port, "--seconds", str(args.seconds)])
