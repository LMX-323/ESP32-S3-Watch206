"""Watch206 on Metalio E-INK4. No port is opened by check or analyze."""
import argparse
from datetime import datetime
from hashlib import sha256
from pathlib import Path
import re
from statistics import median
import struct
import sys
import time
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify_boot import listen

OUT = ROOT / "build/reader-cal"
IMAGE = OUT / "watch206_ram.bin"
RECORD = ROOT.parent / "CodeTalky/backup/README.md"
SCENES = ("mono", "control", "apps", "slide", "partial")
EXTENDED = SCENES + ("battery", "tile", "cover", "fade", "plain")
BEGIN = "W206 BEGIN S3 240 8388608 80 410 502 38 9"
END = "W206 END"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def validate_image(data):
    """Check the S3 image and restrict every load address to the IDF RAM layout."""
    require(24 < len(data) < 360*1024 and data[0] == 0xE9 and data[1] == 4
            and data[12:14] == b"\x09\x00" and data[23] == 1, "Not the S3 RAM image")
    require(b"W206 BEGIN S3" in data, "Wrong application")
    entry = struct.unpack_from("<I", data, 4)[0]
    pos = 24
    checksum = 0xEF
    occupied = []
    for lo, hi in ((0x3FC88000, 0x3FCDB700), (0x3FC88000, 0x3FCDB700),
                   (0x40374000, 0x403CB700), (0x50000000, 0x50000020)):
        require(pos+8 <= len(data), "Missing segment")
        addr, size = struct.unpack_from("<II", data, pos)
        pos += 8
        require(lo <= addr < addr+size <= hi and (size | addr) % 4 == 0 and pos+size <= len(data),
                "Unexpected segment address or size")
        if lo == 0x40374000:
            require(addr <= entry < addr+size, "Entry is outside IRAM")
            addr -= 0x6F0000  # ESP32-S3 IRAM and DRAM share physical blocks.
        require(all(addr+size <= a or addr >= b for a, b in occupied), "Overlapping segments")
        occupied.append((addr, addr+size))
        for v in data[pos:pos+size]:
            checksum ^= v
        pos += size
    require(len(data) == (pos | 15)+33 and data[-33] == checksum and
            sha256(data[:-32]).digest() == data[-32:], "Image checksum failed")
    return entry


def preflight():
    data = IMAGE.read_bytes()
    entry = validate_image(data)
    for file in (IMAGE, ROOT / "sim/timing.inc"):
        digest = (OUT / (file.name + ".sha256")).read_text(encoding="ascii").strip()
        require(sha256(file.read_bytes()).hexdigest() == digest, f"{file.name} changed. Rebuild first")
    print(f"ESP32-S3 RAM image verified, {len(data)} bytes, entry 0x{entry:08x}")


def reader_mac(record):
    with record.open(encoding="utf-8-sig") as stream:
        header = stream.read(256)
    found = re.search(r"\bMAC\s+((?:[0-9a-f]{2}:){5}[0-9a-f]{2})\b", header, re.I)
    require(found and "ESP32-S3" in header and "PSRAM" in header, "Missing Metalio device identity")
    return bytes.fromhex(found[1].replace(":", ""))


def check_device(rom, expected):
    require(not rom.secure_download_mode and not rom.sync_stub_detected and not rom.IS_STUB,
            "Need a fresh ROM connection")
    require(rom.uses_usb_jtag_serial() and bytes(rom.read_mac()) == expected,
            "Not the recorded Metalio reader on native USB")
    require(rom.get_psram_cap() == 1, "Expected 8 MB embedded PSRAM")
    print("Reader matched.", rom.get_chip_description(), rom.get_psram_vendor())


def parse(lines):
    extended = bool(lines and lines[0] == BEGIN+" CCOUNT")
    names = EXTENDED if extended else SCENES
    step = 2 if extended else 1
    require(len(lines) == 2+step*len(names) and (extended or lines[0] == BEGIN)
            and lines[-1] == END, "Incomplete S3 report")
    rows = {}
    for i, name in enumerate(names):
        line = lines[1+i*step]
        fields = line.split()
        require(len(fields) == 16 and fields[:3] == ["W206", "ROW", name] and
                all(re.fullmatch(r"[0-9]{1,8}", v) for v in fields[3:]), "Invalid row " + name)
        px, chunks, tasks, model, *times = map(int, fields[3:])
        require(((px, chunks) == (205820, 14) if name not in ("partial","battery","tile") else
                 0 < px < 205820 and 0 < chunks < 14) and 0 < tasks < 10000 and
                0 < model < 500000 and 0 < min(times) <= max(times) < 1000000,
                "Invalid workload or timing for " + name)
        if extended:
            cycle = lines[2+i*step].split()
            require(len(cycle)==12 and cycle[:3]==["W206","CYC",name] and
                    all(v.isdecimal() and 0<int(v)<240000000 for v in cycle[3:]), "Invalid CCOUNT data")
        rows[name] = model, times
    return rows


def fit_workloads(lines, rows, host):
    """Fit relative time on three pages and the plain-fill control.

    Of the four fitting scenes only Mono uses a large label. Solve for the
    common multiplier and per-task cost first, then its large-label residual.
    """
    large = {s.split()[2]: int(s.split()[3]) for s in host if s.startswith("W206 LARGE ")}
    work = {s.split()[2]: s.split()[3:7] for s in host if s.startswith("W206 ROW ")}
    require(set(work) == set(large) == set(rows), "Missing host replay. Rebuild first")
    tasks = {}
    for i, name in enumerate(rows):
        require(work[name] == lines[1+2*i].split()[3:7], "Replay mismatch on "+name)
        tasks[name] = int(work[name][2])
    measured = {n: median(samples) for n, (_,samples) in rows.items()}
    fit = ("plain", "control", "apps")
    require(all(large[n]==0 for n in fit) and large["mono"]>0, "Unexpected font workload")
    x = [rows[n][0]/measured[n] for n in fit]
    y = [tasks[n]/measured[n] for n in fit]
    xx, yy, xy = sum(z*z for z in x), sum(z*z for z in y), sum(a*b for a,b in zip(x,y))
    det = xx*yy-xy*xy
    require(det>1e-12, "Insufficient workload variation")
    scale = (sum(x)*yy-sum(y)*xy)/det
    task = (sum(y)*xx-sum(x)*xy)/det
    glyph = (measured["mono"]-scale*rows["mono"][0]-task*tasks["mono"])/large["mono"]
    cpu, task_ns, glyph_ns = (round(1000*v) for v in (scale, task, glyph))
    require(100<=cpu<=5000 and 0<=task_ns<=500000 and 0<=glyph_ns<=1000,
            "Out-of-range fit. No settings changed")
    print("scene       S3_us    base_us   fit_us   error   sample")
    errors = []
    stable = True
    for name, (base,times) in rows.items():
        pred = (cpu*base+task_ns*tasks[name]+glyph_ns*large[name])/1000
        err = pred/measured[name]-1
        stable &= median(abs(t-measured[name]) for t in times) <= .10*measured[name]
        check = name not in (*fit, "mono")
        if check:
            errors.append(abs(err))
        print(f"{name:9s} {measured[name]:7} {base:10} {pred:8.0f} {err:+7.1%}   "
              f"{'check' if check else 'train'}")
    print(f"Check scenes: mean absolute error {sum(errors)/len(errors):.2%}, max {max(errors):.2%}")
    require(stable and max(errors)<=.30, "Unstable or inaccurate fit. No settings changed")
    print(f"CPU-only: cpu_permille={cpu}, task_ns={task_ns}, large_px_ns={glyph_ns}")
    return cpu, task_ns, glyph_ns


def analyze(lines, apply=False, host_path=None):
    require(not (apply and host_path), "Archived host workloads are for offline analysis only")
    rows = parse(lines)
    if lines[0].endswith("CCOUNT"):
        for i, (name, (_, times)) in enumerate(rows.items()):
            clocks = [int(v)/240 for v in lines[2+i*2].split()[3:]]
            print(f"{name:9s} counter={median(clocks):.1f} us; timer={median(times)} us")
            require(all(abs(a-b) <= max(100, .05*b) for a,b in zip(clocks,times)),
                    "Cycle counter disagrees with microsecond timer on "+name)
        host = (host_path or OUT/"host.txt").read_text(encoding="ascii").splitlines()
        cpu, task, glyph = fit_workloads(lines, rows, host)
        if apply:
            preflight()
            profile = ROOT/"build/sim/Watch206.ini"
            require(profile.with_suffix(".exe").is_file(), "Build the simulator first")
            config = (f"[timing]\nreader_profile=1\ncpu_permille={cpu}\ntask_ns={task}\n"
                      f"large_px_ns={glyph}\nsetup_us=185\nfitted=0\n")
            if profile.exists():
                require(profile.read_text(encoding="ascii") == config,
                        "Existing simulator settings differ. File left unchanged")
            else:
                with profile.open("x", encoding="ascii") as stream:
                    stream.write(config)
            print("Saved", profile)
        return cpu, task, glyph
    require(not apply, "Need the extended CCOUNT report for a persistent profile")
    # Three complete pages set the common factor. Reserve the transition and
    # the smaller dirty rectangle to expose problems a scalar cannot capture.
    cpu = round(1000 * median(median(rows[n][1])/rows[n][0] for n in SCENES[:3]))
    print("scene     measured_us  model_us  scaled_error  MAD/median")
    errors, jitter = [], []
    for name, (model, times) in rows.items():
        measured = median(times)
        err = model * cpu / 1000 / measured - 1
        mad = median(abs(t-measured) for t in times) / measured
        print(f"{name:9s} {measured:10} {model:9} {err:+12.1%} {mad:11.1%}")
        errors.append(abs(err))
        jitter.append(mad)
    require(100 <= cpu <= 5000, "Factor outside simulator range. No profile written")
    print(f"CPU-only estimate: {cpu} permille. QSPI setup unchanged.")
    if max(jitter) > .10 or max(errors[3:]) > .30 or max(errors[:3]) > .30:
        print("Large jitter or scene mismatch. Treat this as diagnostic only.")
        return None
    print(f"Preview once: .\\build\\sim\\Watch206.exe --mhz=40 --cpu={cpu}")
    return cpu


def collect(port):
    deadline = time.monotonic()+30
    port.timeout = .25
    lines = []
    while time.monotonic() < deadline:
        line = port.readline(256).decode("ascii", errors="ignore").strip()
        if re.search(r"^(?:Guru Meditation|Backtrace:|assert failed:|abort\(\)|E \(\d+\) (?:esp_psram|octal_psram|cpu_start|MSPI|heap_init|spi_flash|spiram):)", line):
            print(line[:220])
        if line.startswith("W206 ERROR"):
            raise RuntimeError(line)
        if line in (BEGIN,BEGIN+" CCOUNT"):
            lines = [line]
        elif lines and line.startswith("W206 "):
            lines.append(line)
            if line == END:
                try:
                    parse(lines)
                    return lines
                except ValueError:
                    lines = []  # The firmware repeats the complete report.
    raise TimeoutError("No complete S3 report received")


def check_port(port_name, expected):
    from serial.tools.list_ports import comports
    matches = [p for p in comports() if p.device.upper() == port_name and
               (p.vid, p.pid) == (0x303A, 0x1001)]
    require(len(matches) == 1, "No ESP USB Serial/JTAG device on the specified COM port")
    serial = re.sub("[:-]", "", matches[0].serial_number or "")
    require(serial.lower() == expected.hex(), "USB identity mismatch. Port left closed")


def verify_recovery(port_name, expected, seconds):
    from esptool.targets.esp32s3 import ESP32S3ROM
    evidence = listen(port_name, seconds, expected, OUT)
    if "downloader" in evidence and not {"ui_ready", "updating"} & evidence:
        # On this reader the first RTS pulse can leave the ROM waiting for
        # download. Recheck the USB device and chip before a single ROM exit.
        check_port(port_name, expected)
        with ESP32S3ROM(port_name, baud=115200) as rom:
            rom.connect(mode="no_reset", attempts=2)
            check_device(rom, expected)
            rom.hard_reset()
        evidence = listen(port_name, seconds, expected, OUT)
    print("Boot checks:", ", ".join(sorted(evidence)))
    require({"project", "version_slot", "ui_ready", "touch", "display"} <= evidence
            and not {"bad_boot", "downloader"} & evidence,
            "Normal reader startup not verified. Check the reader and boot log")


def capture(port_name, record, seconds=14):
    import esptool
    require(esptool.__version__ == "4.8.1", "Use esptool 4.8.1")
    preflight()
    expected = reader_mac(record)
    check_port(port_name, expected)
    require("updating" not in listen(port_name, 2, expected, OUT), "Reader is updating. No reset")
    check_port(port_name, expected)
    try:
        return transfer(port_name, expected)
    finally:
        verify_recovery(port_name, expected, seconds)


def transfer(port_name, expected):
    from esptool.cmds import load_ram
    from esptool.targets.esp32s3 import ESP32S3ROM
    with ESP32S3ROM(port_name, baud=115200) as rom:
        port = rom._port  # esptool 4.8.1 serial_port returns only the COM name.
        try:
            rom.connect(attempts=3)
            check_device(rom, expected)
            load_ram(rom, SimpleNamespace(filename=str(IMAGE)))
            return collect(port)
        finally:
            # Request a normal boot. Also run on errors
            # during download, incomplete serial output, and Ctrl+C.
            try:
                port.dtr = False
                port.rts = True
                time.sleep(.12)
                port.rts = False
                print("USB reset sent. Check normal reader startup.")
            except OSError:
                print("USB unavailable. Release BOOT and reset the reader manually.")


def main(argv=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cmds = cli.add_subparsers(dest="command", required=True)
    cmds.add_parser("check", help="Validate build files offline")
    run = cmds.add_parser("run", help="Load the verified image into RAM once")
    run.add_argument("--port", required=True, type=str.upper)
    run.add_argument("--record", default=RECORD, type=Path, help="CodeTalky backup README")
    run.add_argument("--seconds", default=14, type=int, help="Seconds to observe each boot")
    analyze_cmd = cmds.add_parser("analyze")
    analyze_cmd.add_argument("log", type=Path)
    analyze_cmd.add_argument("--host", type=Path, help="Matching archived host workloads (offline only)")
    analyze_cmd.add_argument("--apply", action="store_true", help="Create a CPU-only simulator profile")
    args = cli.parse_args(argv)
    if args.command == "check":
        preflight()
        return
    if args.command == "run":
        require(re.fullmatch(r"COM[1-9]\d*", args.port), "Specify a Windows COM port")
        require(args.seconds >= 5, "Allow at least 5 seconds for reader startup")
        lines = capture(args.port, args.record, args.seconds)
        path = OUT / datetime.now().strftime("metalio-%Y%m%d-%H%M%S-%f.txt")
        with path.open("x", encoding="ascii") as stream:
            stream.write("\n".join(lines) + "\n")
        print("Captured", path)
    else:
        lines = args.log.read_text(encoding="ascii").splitlines()
    analyze(lines, apply=getattr(args,"apply",False), host_path=getattr(args,"host",None))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, RuntimeError, OSError) as error:
        raise SystemExit(str(error))
