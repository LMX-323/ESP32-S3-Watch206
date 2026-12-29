"""Explicit USB setup for Watch206 MCP1. No port is opened on import."""
from getpass import getpass
import argparse
import json
import os
from pathlib import Path
import re
import secrets
import sys
import time
sys.path.insert(0, str(Path(__file__).resolve().parent))
import bridge


def request(port, cmd):
    ident = secrets.randbelow(900000000)
    prefix = f"!{ident} ".encode()
    port.write(f"@{ident} {cmd}\n".encode("ascii"))
    end = time.monotonic() + 6
    while time.monotonic() < end:
        line = port.readline()
        if line.startswith(prefix):
            return line[len(prefix):].strip().decode("ascii")
    raise TimeoutError("未收到手表应答")


def provision(port, off, credentials=None):
    hello = request(port, "HELLO").split()
    if len(hello)<3 or hello[:2] != ["OK", "W206/1"] or hello[2] not in ("9.2.2-B14-MCP1","9.2.2-B14-MCP2","9.2.2-B15-MCP2","9.2.2-B16-MCP2"):
        raise ValueError("需要 Watch206 MCP1 或 MCP2 固件，未发送配对数据")
    if off:
        if request(port, "WRISTOFF") != "OK":
            raise ValueError("关闭失败")
        bridge.SESSION.unlink(missing_ok=True)
        print("已关闭手表 MCP 并清除电脑配对信息")
        return
    print("仅用于可信内网。签名校验身份，网络内容未加密，审批会传送工具参数和路径。")
    if credentials is None:
        ssid = input("2.4 GHz Wi-Fi 名称 > ").encode()
        password = getpass("Wi-Fi 密码 > ").encode()
    else:
        ssid,password=credentials
    if not 1 <= len(ssid) <= 32 or not 8 <= len(password) <= 63 or b"\0" in ssid+password:
        raise ValueError("名称或密码长度不符合要求")
    key = secrets.token_hex(32)
    epoch = int(time.time())
    if request(port, f"WRIST {ssid.hex()} {password.hex()} {key} {epoch}") != "OK":
        raise ValueError("请先关闭手表 Wi-Fi、B14 热点或上次配对，再通过 USB 重试")
    try:
        for _ in range(30):
            time.sleep(1)
            r = request(port, "WRISTIP")
            if not r.startswith("OK "):
                continue
            session = {"ip": bridge.check_address(r[3:]), "key": key, "expires": epoch+28800}
            if bridge.exchange(session, "ping").get("status") != "online":
                raise ValueError("配对验证失败")
            path = bridge.SESSION
            tmp = path.with_suffix(".new")
            tmp.write_text(json.dumps(session), encoding="utf8")
            os.replace(tmp, path)
            print("配对成功。有效期最长 8 小时，手表重启即失效。")
            return
        raise TimeoutError("Wi-Fi 未取得地址")
    except BaseException:
        request(port, "WRISTOFF")
        raise


def main():
    import serial
    from serial.tools.list_ports import comports
    parser = argparse.ArgumentParser()
    parser.add_argument("port")
    parser.add_argument("--off", action="store_true")
    args = parser.parse_args()
    if not bridge.SESSION.parent.joinpath("bridge.py").is_file():
        raise ValueError("请先安装电脑端")
    if not re.fullmatch(r"COM[0-9]+", args.port.upper()):
        raise ValueError("需要指定 COM 端口")
    matches = [p for p in comports() if p.device.upper() == args.port.upper()
               and (p.vid, p.pid) == (0x303a, 0x1001)]
    if len(matches) != 1:
        raise ValueError("目标端口不是已确认的 ESP32-S3 USB 端口")
    with_port = serial.Serial(None, 115200, timeout=.3, write_timeout=1)
    with_port.dtr = with_port.rts = False
    with_port.port = matches[0].device
    with with_port as port:
        provision(port, args.off)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as err:
        raise SystemExit(str(err))
