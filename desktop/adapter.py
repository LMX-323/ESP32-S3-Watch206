"""Watch206 v1 PC codec. No network, account, hook, microphone or pairing access."""
import json
import re
import secrets
import time

WEATHER, CODEX, MESSAGE, ACK, REPLY = (
    "down/weather", "down/codex", "down/message", "up/ack", "up/reply")
LIMITS = {WEATHER: 3600, CODEX: 120, MESSAGE: 60, ACK: 60, REPLY: 60}
COMMON = {"v", "ts", "ttl", "id"}
STATES = ("idle", "running", "waiting", "done", "failed", "unknown")


def require(ok):
    if not ok:
        raise ValueError("invalid Watch206 packet")


def integer(x, low, high):
    return type(x) is int and low <= x <= high


def topic(device, kind):
    require(re.fullmatch("[a-z0-9-]{1,24}", device) and kind in LIMITS)
    return f"watch206/v1/{device}/{kind}"


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs))
    return obj


def encode(obj):
    raw = json.dumps(obj, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode()
    require(len(raw) <= 512)
    return raw


def decode(raw, kind, now):
    require(isinstance(raw, bytes) and 0 < len(raw) <= 512 and kind in LIMITS)
    obj = json.loads(raw.decode("utf-8"), object_pairs_hook=unique)
    require(type(obj) is dict and COMMON <= obj.keys())
    require(integer(obj["v"], 1, 1) and integer(obj["ts"], 1704067200, 2**32 - 1))
    require(now >= 1704067200)
    require(isinstance(obj["id"], str) and re.fullmatch("[A-Za-z0-9_-]{1,32}", obj["id"]))
    require(integer(obj["ttl"], 1, LIMITS[kind]))
    require(obj["ts"] <= now + 5 and now < obj["ts"] + obj["ttl"])
    return obj


def weather(j2):
    """Match mcpwatch/weather_data.h. Never pass the provider body to MQTT."""
    row = j2["current_condition"][0]
    temp, code = row["temp_C"], row["weatherCode"]
    for value in (temp, code):
        require(isinstance(value, str) and re.fullmatch(r"[+-]?[0-9]{1,3}", value))
    temp, code = int(temp), int(code)
    require(-90 <= temp <= 60 and 113 <= code <= 395)
    sky = 1 if code == 113 else 2 if code < 176 or code in (248, 260) else 3
    return {"sky": sky, "celsius": temp}


def codex(event):
    """Only use a stream already scoped to one user-selected run."""
    states = {"thread.started": "idle", "turn.started": "running",
              "turn.completed": "done", "turn.failed": "failed"}
    if event.get("type") in states:
        state = states[event["type"]]
        pct = None
    elif event.get("method") == "turn/started":
        state, pct = "running", None
    elif event.get("method") == "turn/completed":
        end = event["params"]["turn"]["status"]
        state = {"completed": "done", "failed": "failed"}.get(end, "unknown")
        pct = None
    elif "state" in event and "type" not in event and "method" not in event:
        state, pct = event["state"], event.get("remainingPct")
    else:
        return None
    require(state in STATES and (pct is None or integer(pct, 0, 100)))
    return {"state": state, "remainingPct": pct}


def check_down(kind, obj, validate):
    fields = obj.keys() - COMMON
    if kind == WEATHER:
        require(fields == {"celsius", "sky"} and integer(obj["celsius"], -90, 60)
                and integer(obj["sky"], 1, 3))
    elif kind == CODEX:
        require(fields == {"state", "remainingPct"})
        codex(obj)
    else:
        require(kind == MESSAGE and fields == {"name", "arguments"})
        name, args = obj["name"], obj["arguments"]
        require(name in ("notify", "ask_choice", "ask_text") and isinstance(args, dict))
        validate(name, args)
        require(args["message"].isprintable())
        require(obj["ttl"] == args.get("timeout_seconds", args.get("seconds", 5)))
        encode(obj)


def check_up(kind, obj, request, original):
    require(obj["ts"] >= original["ts"] - 5)
    payload = {k: v for k, v in obj.items() if k not in COMMON}
    status = payload.get("status")
    if kind == ACK and request in (WEATHER, CODEX):
        require(set(payload) == {"status"} and status in ("ok", "busy", "rejected"))
    elif kind == REPLY and request == MESSAGE:
        name = original["name"]
        if status in ("timeout", "busy", "rejected") or (status == "shown" and name == "notify"):
            require(set(payload) == {"status"})
        elif status == "answered" and name == "ask_choice":
            buttons = original["arguments"]["buttons"]
            require(set(payload) == {"status", "index", "button"})
            require(integer(payload["index"], 0, len(buttons) - 1))
            require(buttons[payload["index"]] == payload["button"])
        else:
            require(status == "answered" and name == "ask_text" and set(payload) == {"status", "text"})
            value = payload["text"]
            require(isinstance(value, str) and value.strip() and value.isprintable() and len(value.encode()) <= 48)
    else:
        raise ValueError("unexpected reply")
    return payload


class Adapter:
    """Single owner per device. Feed incoming packets from a queue on that thread."""
    def __init__(self, device, validate, clock=time.time):
        self.device, self.validate, self.clock = device, validate, clock
        self.pending = {}
        self.latest = {}

    def purge(self, now):
        self.pending = {i: (k, o) for i, (k, o) in self.pending.items()
                        if now < o["ts"] + o["ttl"]}

    def prepare(self, kind, data, *, observed=None):
        dest = topic(self.device, kind)
        now = int(self.clock())
        self.purge(now)
        require(kind in (WEATHER, CODEX, MESSAGE) and not COMMON.intersection(data))
        ttl = LIMITS[kind]
        stamp = now if observed is None else observed
        require(observed is None or (kind == WEATHER and integer(stamp,now-ttl+1,now)))
        if kind == MESSAGE:
            require(not any(k == MESSAGE for k, _ in self.pending.values()))
            args = dict(data["arguments"])
            data = {**data, "arguments": args}
            require(data["name"] in ("notify", "ask_choice", "ask_text"))
            self.validate(data["name"], args)
            ttl = args.get("timeout_seconds", args.get("seconds", 5))
        else:
            require(stamp > self.latest.get(kind, 0))
        obj = {"v": 1, "id": secrets.token_urlsafe(9), "ts": stamp, "ttl": ttl, **data}
        raw = encode(obj)
        obj = decode(raw, kind, now)
        check_down(kind, obj, self.validate)
        if kind != MESSAGE:
            self.latest[kind] = stamp
            self.pending = {i: pair for i, pair in self.pending.items() if pair[0] != kind}
        self.pending[obj["id"]] = kind, obj
        return dest, raw, kind != MESSAGE

    def accept(self, source, raw, retained=False):
        try:
            require(not retained)
            kind = {topic(self.device, k): k for k in (ACK, REPLY)}[source]
            now = int(self.clock())
            self.purge(now)
            obj = decode(raw, kind, now)
            request, original = self.pending[obj["id"]]
            payload = check_up(kind, obj, request, original)
            del self.pending[obj["id"]]
            return obj["id"], payload
        except (ValueError, KeyError, TypeError, RecursionError):
            return None
