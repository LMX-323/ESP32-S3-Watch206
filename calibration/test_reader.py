"""Offline tests with esptool 4.8.1. No real serial port is opened."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import reader

MAC = bytes.fromhex("020000000001")
BOOT = {"project", "version_slot", "ui_ready", "touch", "display"}
REPORT = Path(__file__).with_name("metalio-s3.txt").read_text("ascii").splitlines()
HOST = Path(__file__).with_name("metalio-host.txt")


def synthetic():
    raw = (reader.OUT / "host.txt").read_text("ascii").splitlines()
    rows = []
    for line in [s for s in raw if s.startswith("W206 ROW ")][:len(reader.SCENES)]:
        prefix = line.split()[:7]
        rows.append(" ".join(prefix + [str(2*int(prefix[-1]))]*9))
    return [reader.BEGIN, *rows, reader.END]


class Port:
    def __init__(self, reports):
        self.lines = iter(reports)
        self.resets = []
        self.dtr = None

    @property
    def rts(self):
        return self.resets[-1]

    @rts.setter
    def rts(self, val):
        self.resets.append(val)

    def readline(self, limit):
        line = next(self.lines, None)
        if line is None:
            raise OSError("disconnected")
        return (line + "\r\n").encode("ascii")


class FakeROM:
    """Only implement ROM RAM transfer methods. Unexpected operations fail."""
    CHIP_NAME = "ESP32-S3"
    ESP_RAM_BLOCK = 0x1800
    sync_stub_detected = secure_download_mode = IS_STUB = False

    def __init__(self, reports):
        self._port = Port(reports)
        self.blocks = []
        self.entry = None
        self.mac = MAC
        self.modes = []
        self.hard_resets = 0

    def __enter__(self): return self
    def __exit__(self, *args): pass
    def connect(self, attempts, mode="default"): self.modes.append(mode)
    def hard_reset(self): self.hard_resets += 1
    def uses_usb_jtag_serial(self): return True
    def get_psram_cap(self): return 1
    def get_chip_description(self): return self.CHIP_NAME
    def get_psram_vendor(self): return "mock"
    def read_mac(self): return tuple(self.mac)

    def mem_begin(self, size, count, block, addr):
        self.blocks.append([addr, bytearray()])

    def mem_block(self, data, seq):
        self.blocks[-1][1].extend(data)

    def mem_finish(self, addr):
        self.entry = addr


def simulate(rom, serial=MAC.hex(), events=(set(), BOOT)):
    usb = SimpleNamespace(device="COM99", vid=0x303A, pid=0x1001, serial_number=serial)
    with patch("reader.listen", side_effect=events), \
         patch("esptool.targets.esp32s3.ESP32S3ROM", return_value=rom), \
         patch("serial.tools.list_ports.comports", return_value=[usb]), \
         patch("reader.reader_mac", return_value=MAC), patch("reader.time.sleep"), \
         redirect_stdout(StringIO()):
        return reader.capture("COM99", None)


class Check(unittest.TestCase):
    def test_load_and_reset(self):
        lines = synthetic()
        rom = FakeROM(["boot", reader.BEGIN, reader.END, *lines])
        self.assertEqual(simulate(rom), lines)
        self.assertEqual(rom._port.resets, [True, False])
        self.assertFalse(rom._port.dtr)
        data = reader.IMAGE.read_bytes()
        self.assertEqual(rom.entry, reader.validate_image(data))
        self.assertEqual(len(rom.blocks), data[1])
        pos = 24
        for addr, payload in rom.blocks:
            self.assertEqual((addr, len(payload)), struct.unpack_from("<II", data, pos))
            pos += 8
            self.assertEqual(payload, data[pos:pos+len(payload)])
            pos += len(payload)

    def test_wrong_usb(self):
        rom = FakeROM([])
        with self.assertRaisesRegex(ValueError, "USB identity"):
            simulate(rom, "000000000000")
        self.assertFalse(rom.blocks or rom._port.resets)

    def test_recover_from_downloader(self):
        rom = FakeROM(REPORT)
        self.assertEqual(simulate(rom, events=[set(), {"downloader"}, BOOT]), REPORT)
        self.assertEqual(rom.modes, ["default", "no_reset"])
        self.assertEqual(rom.hard_resets, 1)

    def test_update_and_failed_boot(self):
        rom = FakeROM(REPORT)
        with self.assertRaisesRegex(ValueError, "updating"):
            simulate(rom, events=[{"updating"}])
        self.assertFalse(rom.modes or rom.blocks or rom._port.resets)
        for events in (BOOT - {"display"}, BOOT | {"bad_boot"}, set()):
            with self.assertRaisesRegex(ValueError, "startup not verified"):
                simulate(FakeROM(REPORT), events=[set(), events])

    def test_reader_fit(self):
        with redirect_stdout(StringIO()):
            self.assertEqual(reader.analyze(REPORT, host_path=HOST), (1118, 87431, 160))
            with self.assertRaisesRegex(ValueError, "offline analysis only"):
                reader.analyze(REPORT, apply=True, host_path=HOST)
            for line, field, error in [(2, 3, "counter"), (1, 5, "Replay mismatch")]:
                bad = REPORT.copy()
                columns = bad[line].split()
                columns[field] = "1"
                bad[line] = " ".join(columns)
                with self.assertRaisesRegex(ValueError, error):
                    reader.analyze(bad, host_path=HOST)

    def test_wrong_chip(self):
        rom = FakeROM([])
        rom.mac = bytes(6)
        with self.assertRaisesRegex(ValueError, "recorded"):
            simulate(rom)
        self.assertFalse(rom.blocks)
        self.assertEqual(rom._port.resets, [True, False])

    def test_disconnect(self):
        rom = FakeROM([reader.BEGIN])
        with self.assertRaises(OSError):
            simulate(rom)
        self.assertEqual(rom._port.resets, [True, False])

    def test_bad_images(self):
        data = reader.IMAGE.read_bytes()
        for offset, replacement in [(24, 0x42000000), (4, 0x3c000000), (15000, 0xffffffff)]:
            bad = bytearray(data)
            struct.pack_into("<I", bad, offset, replacement)
            with self.assertRaises(ValueError):
                reader.validate_image(bad)

    def test_estimation(self):
        rows = synthetic()
        with redirect_stdout(StringIO()):
            self.assertEqual(reader.analyze(rows), 2000)
            rows[-2] = " ".join(rows[-2].split()[:7] + ["99999"]*9)
            self.assertIsNone(reader.analyze(rows))

    def test_reject_host_and_incomplete(self):
        host = (reader.OUT / "host.txt").read_text("ascii").splitlines()
        for lines in (host, synthetic()[1:], synthetic()[:-1]):
            with self.assertRaises(ValueError):
                reader.parse(lines)


if __name__ == "__main__":
    unittest.main(verbosity=2)
