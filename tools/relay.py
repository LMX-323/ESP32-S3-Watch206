"""Local prototype. Private child-process pipes only, no socket or Codex access."""
import hmac
import json
import os
import sys
import time


class Status:
    def __init__(self, reader, writer):
        if len(reader) < 32 or len(writer) < 32 or reader == writer:
            raise ValueError("supply two distinct random tokens")
        self.reader, self.writer = reader, writer
        self.value = None
        self.updated = 0

    def request(self, msg):
        if not isinstance(msg, dict) or type(msg.get("token")) is not str:
            return {"error": "denied"}
        token = msg["token"].encode()
        if msg.get("op") == "get" and hmac.compare_digest(token, self.reader):
            if self.value is None or time.monotonic() - self.updated > 120:
                return {"state": "unknown", "remainingPct": None}
            return self.value.copy()
        if msg.get("op") == "status" and hmac.compare_digest(token, self.writer):
            state, pct = msg.get("state"), msg.get("remainingPct")
            if state not in ("idle", "running", "waiting", "done", "failed"):
                return {"error": "invalid"}
            if pct is not None and (type(pct) is not int or not 0 <= pct <= 100):
                return {"error": "invalid"}
            self.value = {"state": state, "remainingPct": pct}
            self.updated = time.monotonic()
            return {"ok": True}
        return {"error": "denied"}


if __name__ == "__main__":
    relay = Status(os.environ.pop("WATCH_READ").encode(), os.environ.pop("WATCH_WRITE").encode())
    while line := sys.stdin.buffer.readline(4097):
        if len(line) > 4096 or not line.endswith(b"\n"):
            break
        try:
            response = relay.request(json.loads(line))
        except (ValueError, RecursionError):
            response = {"error": "invalid"}
        print(json.dumps(response), flush=True)
