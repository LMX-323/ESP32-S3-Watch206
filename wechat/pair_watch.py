from pathlib import Path
import sys
from serial.tools.list_ports import comports

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "mcpwatch"))
import pair

if __name__ == "__main__":
    ports = [p.device for p in comports() if (p.vid, p.pid) == (0x303a, 0x1001)]
    if len(ports) != 1:
        raise SystemExit("请只连接一块 ESP32-S3 手表，再运行配对。")
    sys.argv = [sys.argv[0], ports[0]]
    try:
        pair.main()
    except (ValueError, OSError) as err:
        raise SystemExit(str(err))
