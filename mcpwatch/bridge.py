"""Watch206 MCP stdio and Codex approval adapter. No discovery or background queue."""
import hmac
import http.client
import ipaddress
import json
from pathlib import Path
import re
import secrets
import sys
import time

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "upstream"))
import watch_queue as wq

SESSION = Path.home() / ".codex" / "watch206-mcp" / "session.json"
BUTTONS = ["Allow", "Deny", "Ask in terminal"]
MESSAGE = {"type": "string", "minLength": 1, "maxLength": 500}
WAIT = {"type": "integer", "minimum": 5, "maximum": 50, "default": 45}


def tool(name, description, extra, required=()):
    return {"name": name, "description": description,
            "inputSchema": {"type": "object", "additionalProperties": False,
                            "properties": {"message": MESSAGE, **extra},
                            "required": ["message", *required]}}


TOOLS = [
    {"name": "status", "description": "Check whether Watch206 answers a signed ping.",
     "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False}},
    tool("notify", "Display a short message on Watch206. Use only for requested wrist notifications.",
         {"seconds": {"type": "integer", "minimum": 2, "maximum": 60},
          "quiet": {"type": "boolean"}}),
    tool("ask_choice", "Ask a non-sensitive question on Watch206. Never authorizes actions.",
         {"buttons": {"type": "array", "minItems": 1, "maxItems": 4, "uniqueItems": True,
                      "items": {"type": "string", "minLength": 1, "maxLength": 7}},
          "timeout_seconds": WAIT}, ["buttons"]),
    tool("ask_text", "Ask for a short reply on Watch206. Voice-capable watches offer offline Paraformer dictation with manual confirmation or keyboard. Do not request secrets.",
         {"timeout_seconds": WAIT}),
]


def check_address(ip):
    addr = ipaddress.IPv4Address(ip)
    if not any(addr in ipaddress.ip_network(net) for net in
               ("192.168.0.0/16", "172.16.0.0/12", "10.0.0.0/8")):
        raise ValueError("Watch206 needs a private LAN address")
    return str(addr)


def exchange(session, method, params=None, timeout=2):
    key = session["key"]
    if not re.fullmatch("[0-9a-f]{64}", key):
        raise ValueError("Invalid pairing")
    ident = secrets.randbelow(2**30)
    data = json.dumps({"jsonrpc": "2.0", "id": ident, "method": method, "params": params or {}},
                      ensure_ascii=False, separators=(",", ":")).encode()
    if len(data) > 4096:
        raise ValueError("Message too large")
    path, auth = wq.watch_auth(key, "/mcp", data)
    conn = http.client.HTTPConnection(check_address(session["ip"]), 80, timeout=1.5)
    try:
        conn.connect()
        conn.sock.settimeout(timeout)
        conn.request("POST", path, body=data, headers={"Authorization": auth,
                                                     "Content-Type": "application/json", "Connection": "close"})
        response = conn.getresponse()
        if method == "watch206/voice" and response.status == 200 and response.getheader("Content-Type") == "application/octet-stream":
            if "review" in params:
                raise ValueError("Unexpected audio on review")
            return decode_voice(key, auth, response.read(320029))
        raw = response.read(8193)
        sig = response.getheader("X-MCPWatch-Sig", "")
        expected = wq.answer_sig(key, auth.rsplit(" ", 1)[1], 200, raw)
        if response.status != 200 or len(raw) > 8192 or not hmac.compare_digest(expected, sig):
            raise ValueError("Unauthenticated watch response")
        reply = json.loads(raw)
        if reply["id"] != ident or reply["jsonrpc"] != "2.0":
            raise ValueError("Unmatched response")
        return reply["result"]["structuredContent"]
    finally:
        conn.close()


def voice_cipher(key):
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    return AESGCM(hmac.digest(key.encode("ascii"), b"watch206-voice-v1", "sha256"))


def decode_voice(key, auth, packet):
    if len(packet) % 2 or not 12828 <= len(packet) <= 320028:
        raise ValueError("Invalid PCM size")
    return voice_cipher(key).decrypt(packet[:12], packet[12:], auth.encode("ascii"))


def windows_dictate(pcm, timeout):
    import subprocess
    result = subprocess.run([str(ROOT / "Dictate.exe")], input=pcm, capture_output=True,
                            creationflags=subprocess.CREATE_NO_WINDOW, timeout=timeout, check=True)
    return result.stdout.decode("utf-8-sig").strip()


_asr_pool = _asr_loaded = None


def _load_model():
    import importlib.util
    spec = importlib.util.spec_from_file_location("paraformer_local", ROOT / "paraformer_local.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module, module.load_engine()


def warmup():
    global _asr_pool, _asr_loaded
    if _asr_loaded is None and (ROOT / "paraformer_local.py").is_file():
        from concurrent.futures import ThreadPoolExecutor
        _asr_pool = ThreadPoolExecutor(max_workers=1)
        _asr_loaded = _asr_pool.submit(_load_model)


def dictate(pcm, timeout):
    warmup()
    if _asr_loaded is None:
        return windows_dictate(pcm, timeout)
    def recognize():
        module, engine = _asr_loaded.result()
        return module.transcribe(pcm, engine)
    try:
        return _asr_pool.submit(recognize).result(timeout=timeout)
    except Exception as exc:
        raise OSError("Offline Paraformer unavailable") from exc


def ask_voice(session, args):
    import base64
    import subprocess
    deadline = time.monotonic() + args["timeout_seconds"]
    prompt = args["message"]
    text = ""
    tries = 0
    while (remaining := int(deadline - time.monotonic())) > 0:
        params = {"seconds": remaining}
        if text:
            nonce = secrets.token_bytes(12)
            sealed = voice_cipher(session["key"]).encrypt(nonce, text.encode(), b"review")
            params["review"] = base64.b64encode(nonce + sealed).decode("ascii")
        else:
            params["message"] = prompt
        ans = exchange(session, "watch206/voice", params, remaining + 3)
        if time.monotonic() >= deadline:
            break
        if isinstance(ans, bytes):
            if text:
                raise ValueError("Unexpected second recording")
            try:
                text = dictate(ans, min(8, max(.1, deadline - time.monotonic())))
            except (OSError, UnicodeError, subprocess.SubprocessError):
                text = ""
            finally:
                del ans
            if text and len(text.encode()) <= 512 and text.isprintable():
                continue
            prompt = "没有识别到短句，请重说或改用键盘。"
            status = "retry"
        else:
            status = ans.get("status")
        if status == "confirmed" and text:
            return {"status": "answered", "text": text}
        if status == "retry":
            tries += 1
            text = ""
            if tries < 3:
                continue
            status = "keyboard"
        if status == "keyboard":
            seconds = int(deadline - time.monotonic())
            if seconds < 1:
                break
            return exchange(session, "tools/call", {"name": "ask_text",
                            "arguments": {**args, "timeout_seconds": seconds}}, seconds + 2)
        return {"status": "timeout" if status == "cancelled" else "unavailable"}
    return {"status": "timeout"}


def call(name, args, approval=False):
    if not SESSION.exists():
        return {"status": "unpaired"}
    session = json.loads(SESSION.read_text(encoding="utf-8"))
    if session["expires"] <= time.time():
        return {"status": "expired"}
    ping = exchange(session, "ping")
    if ping.get("status") != "online" or name == "status":
        return ping
    if (not approval and name == "ask_text" and ping.get("voice") is True
            and ((ROOT / "paraformer_local.py").is_file() or (ROOT / "Dictate.exe").is_file())):
        try:
            voice_cipher(session["key"])
        except ImportError:
            pass
        else:
            warmup()
            return ask_voice(session, args)
    return exchange(session, "watch206/permission" if approval else "tools/call",
                    {"name": name, "arguments": args}, args.get("timeout_seconds", 5) + 2)


def validate(name, args):
    schema = next(t["inputSchema"] for t in TOOLS if t["name"] == name)
    if not isinstance(args, dict) or set(args) - schema["properties"].keys():
        raise ValueError()
    if name == "status":
        return
    msg = args["message"]
    if not isinstance(msg, str) or not msg.strip() or len(msg) > 500 or "\0" in msg:
        raise ValueError()
    if name == "ask_choice":
        buttons = args["buttons"]
        if (not isinstance(buttons, list) or not 1 <= len(buttons) <= 4 or
                any(not isinstance(x, str) or not x.strip() or not x.isprintable() or
                    len(x) > 7 or len(x.encode()) > 24 for x in buttons) or
                len(set(buttons)) != len(buttons)):
            raise ValueError()
    for field, val in args.items():
        prop = schema["properties"][field]
        if prop["type"] == "integer" and (type(val) is not int or not prop["minimum"] <= val <= prop["maximum"]):
            raise ValueError()
        if prop["type"] == "boolean" and type(val) is not bool:
            raise ValueError()
    if name.startswith("ask_"):
        args.setdefault("timeout_seconds", 45)


def permission(event):
    if event.get("hook_event_name") != "PermissionRequest":
        return {}
    tool_name, args = event.get("tool_name"), event.get("tool_input")
    if not isinstance(tool_name, str) or not tool_name or not isinstance(args, dict) or not args:
        return {}
    # ASCII JSON preserves the entire command, including controls and uncommon glyphs.
    message = json.dumps({"tool": tool_name, "cwd": event.get("cwd", ""), "input": args},
                         ensure_ascii=True, indent=1)
    if len(message) > 2048:
        return {}
    try:
        answer = call("ask_choice", {"message": message, "timeout_seconds": 50}, approval=True)
    except (OSError, ValueError, KeyError, TypeError, http.client.HTTPException):
        return {}
    if not isinstance(answer, dict):
        return {}
    idx = answer.get("index")
    if (answer.get("status") == "answered" and type(idx) is int and idx in (0, 1)
            and answer.get("button") == BUTTONS[idx]):
        return {"hookSpecificOutput": {"hookEventName": "PermissionRequest",
                "decision": {"behavior": ("allow", "deny")[idx]}}}
    return {}


def handle(req):
    if "id" not in req:
        return None
    method = req.get("method")
    reply = {"jsonrpc": "2.0", "id": req["id"]}
    p = req.get("params") or {}
    if method == "initialize":
        version = p.get("protocolVersion")
        if version not in ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"):
            version = "2025-06-18"
        result = {"protocolVersion": version, "capabilities": {"tools": {}},
                  "serverInfo": {"name": "watch206", "version": "1.0.0"}}
    elif method == "ping":
        result = {}
    elif method == "tools/list":
        result = {"tools": TOOLS}
    elif method == "tools/call":
        name, args = p.get("name"), p.get("arguments", {})
        try:
            validate(name, args)
        except (KeyError, ValueError, TypeError, StopIteration):
            return {**reply, "error": {"code": -32602, "message": "Invalid watch tool or arguments"}}
        try:
            out = call(name, args)
        except Exception:
            out = {"status": "offline"}
        result = {"structuredContent": out, "content": [{"type": "text", "text": json.dumps(out, ensure_ascii=False)}],
                  "isError": name != "status" and out.get("status") not in ("answered", "shown", "timeout")}
    else:
        return {**reply, "error": {"code": -32601, "message": "Unknown method"}}
    return {**reply, "result": result}


if __name__ == "__main__":
    wq.utf8_stdio()
    if sys.argv[1:] == ["permission"]:
        try:
            output = permission(json.load(sys.stdin))
        except Exception:
            output = {}
        print(json.dumps(output))
    else:
        for line in sys.stdin:
            try:
                output = handle(json.loads(line))
            except Exception:
                output = {"jsonrpc": "2.0", "id": None, "error": {"code": -32600, "message": "Invalid request"}}
            if output is not None:
                print(json.dumps(output), flush=True)
