"""One watch interaction per run. No server, queue or message history."""
import json
import re
import subprocess
import sys
import time
from functools import lru_cache
from pathlib import Path

HERE = Path(__file__).resolve().parent
MCP = HERE.parent / "mcpwatch"
sys.path.insert(0, str(MCP))
import bridge

ERRORS = {
    "offline": "没有检测到运行中的电脑版微信。",
    "window": "请双击微信会话打开独立窗口，核对完整标题并关闭重名窗口。",
    "list": "未找到唯一的消息列表。请检查微信版本和辅助功能。",
    "editor": "微信未提供可核对的输入框，已停用发送。",
    "button": "微信没有可用的发送按钮。",
    "draft": "输入框只读或已有草稿，不会覆盖。",
    "changed": "窗口或末条消息已变化，请重新查看。",
    "uia": "无法读取微信控件，请检查微信是否已解锁。",
    "unpaired": "手表尚未配对。请先运行配对脚本。",
    "expired": "配对已过期，请重新配对。",
    "busy": "手表正在处理其他操作。",
    "timeout": "已取消或超时。",
    "stopped": "已停止。",
    "watch": "手表连接或应答校验失败。",
    "reply": "请使用手表字库支持的单行文字，最多 64 个字符。",
    "title": "请输入可在手表完整显示的窗口标题，最多 32 个字符。",
    "empty": "窗口末项不是普通文字。可选择等待下一条文字。",
}

class Blocked(Exception):
    def __init__(self, code):
        self.code = code
        super().__init__(ERRORS.get(code, "操作中止。"))


@lru_cache(maxsize=1)
def glyphs():
    # Mirror the actual MCP2 font so a missing glyph cannot disguise a recipient.
    src = (MCP / "wrist_21.c").read_text(encoding="utf-8")
    chars = set()
    for start, size, table in re.findall(
            r"\.range_start = (\d+), \.range_length = (\d+),[^\n]+\s+\.unicode_list = (\w+)", src):
        if table == "NULL":
            offsets = range(int(size))
        else:
            block = src.split(" " + table + "[] = {", 1)[1].split("}", 1)[0]
            offsets = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", block)]
        chars.update(chr(int(start) + i) for i in offsets)
    return chars


def readable(s, limit):
    return (isinstance(s, str) and 0 < len(s) <= limit and s == s.strip()
            and s.isprintable() and set(s) <= glyphs())


def desktop(request):
    try:
        result = subprocess.run([str(HERE / "WeixinUI.exe")],
            input=(json.dumps(request) + "\n").encode(), capture_output=True, timeout=10,
            check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        obj = json.loads(result.stdout)
    except (OSError, ValueError, subprocess.SubprocessError):
        raise Blocked("uia") from None
    if "error" in obj:
        raise Blocked(obj["error"])
    return obj


def watch(name, args):
    try:
        bridge.validate(name, args)
        return bridge.call(name, args)
    except Exception:
        raise Blocked("watch") from None


def diagnose(title):
    if not readable(title, 32):
        raise Blocked("title")
    info = desktop({"title": title, "probe": True})
    status = "末条文字可读取。" if info["text"] else "已定位窗口，末项不是普通文字。"
    return status + ERRORS.get(info["issue"], "已找到输入框和发送按钮，未尝试写入。")


def check(status, expected):
    if status.get("status") != expected:
        raise Blocked(status.get("status", "watch"))


def preview(s):
    s = " ".join(s.split())
    return "".join(c if c in glyphs() else "?" for c in s[:180]) + ("..." if len(s)>180 else "")


def run(title, stop, progress, *, demo=False, live=False, wait=False, ask=watch, pc=desktop):
    if demo and live:
        raise Blocked("stopped")
    if not readable(title, 32):
        raise Blocked("title")
    deadline = time.monotonic() + 600

    def guard():
        if stop.is_set():
            raise Blocked("stopped")
        if time.monotonic() >= deadline:
            raise Blocked("timeout")

    def read():
        guard()
        snap = pc({"title": title})
        if snap["title"] != title or not snap["window"]:
            raise Blocked("changed")
        return snap

    def card(text, buttons=None):
        guard()
        args = {"message": text, "timeout_seconds": 45}
        if buttons:
            args["buttons"] = buttons
        res = ask("ask_choice" if buttons else "ask_text", args)
        guard()
        check(res, "answered")
        if not buttons:
            return res.get("text")
        i = res.get("index")
        if type(i) != int or not 0 <= i < len(buttons) or buttons[i] != res.get("button"):
            raise Blocked("watch")
        return buttons[i]

    guard()
    if ask is watch:
        check(ask("status", {}), "online")
    if demo:
        msg = {"body":"明天下午三点见，时间方便吗？"}
    else:
        msg = read()
        if wait:
            progress("等待窗口末条文字变化，最多 10 分钟…")
            while True:
                stop.wait(2)
                new = read()
                if new["window"] != msg["window"]:
                    raise Blocked("changed")
                if new["body"].strip() and (new["item"], new["body"]) != (msg["item"], msg["body"]):
                    msg = new
                    break
        if not msg["body"].strip() or not msg["item"]:
            raise Blocked("empty")
    deadline = time.monotonic() + 150
    mode = "微信回复" if live else "演示" if demo else "只读预览"
    progress("等待选择回复…")
    reply = card(f"{mode} / {title}\n末条文字\n{preview(msg['body'])}",
                 ["收到", "稍等一下", "自定义", "忽略"])
    if reply == "忽略":
        return "已忽略。"
    if reply == "自定义":
        reply = card(f"{mode} / {title}\n输入后还需核对。")
    if not readable(reply, 64):
        raise Blocked("reply")
    progress("请核对聊天窗口和完整回复…")
    confirm = "发送微信" if live else "确认预览"
    if card(f"{mode}\n发给 {title}\n回复内容\n{reply}", ["取消", confirm]) != confirm:
        return "已取消。"
    if not live:
        return "预览完成，未发送。回复为「" + reply + "」"
    guard()
    if read() != msg:
        raise Blocked("changed")
    guard()
    # This is the only operation that can change the Weixin window. Never retry.
    try:
        result = pc({**msg, "reply": reply})
        if result.get("status") != "invoked":
            raise Blocked("uia")
    except Blocked as err:
        return str(err) + " 请检查微信草稿和发送记录，程序不会重试。"
    return "已调用微信发送按钮，请在电脑核对结果。"
