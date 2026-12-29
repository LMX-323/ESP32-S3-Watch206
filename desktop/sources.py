"""Read one explicitly selected local rollout. No account or conversation export."""
import datetime as dt
import json
import os
from pathlib import Path
import re
import subprocess as sp
import time

import adapter

UUID = r"[a-f0-9]{8}-(?:[a-f0-9]{4}-){3}[a-f0-9]{12}"
# Anchor to the outer record. Never match an event quoted in a chat/tool body.
HEADER = re.compile(rb'^\{"timestamp":"([0-9T:.+Z-]{18,40})","type":"event_msg","payload":\{"type":"([a-z_]+)"[,}]')
KINDS = {"task_started":"running", "turn_started":"running",
         "task_complete":"done", "turn_complete":"done",
         "turn_aborted":"idle", "turn_failed":"failed"}
ACTIVITY = {"token_count","agent_message","agent_reasoning","exec_command_begin","exec_command_end"}


def select(value):
    ident = value.strip().lower().removeprefix("codex://threads/").rstrip("/")
    if not re.fullmatch(UUID, ident):
        raise ValueError("invalid thread id")
    return ident


def locate(value, sessions=None):
    ident = select(value)
    base = (sessions or Path(os.getenv("CODEX_HOME", Path.home()/".codex"))/"sessions").resolve()
    paths = list(base.glob(f"????/??/??/rollout-*-{ident}.jsonl"))
    if len(paths) != 1 or not paths[0].resolve().is_relative_to(base) or paths[0].is_symlink():
        raise ValueError("selected thread unavailable")
    return paths[0]


class Rollout:
    """Read bounded event headers only. Local CLI log format is not a stable API."""
    def __init__(self, path):
        self.path = path
        self.reset()

    def reset(self):
        self.offset = 0
        self.state = "unknown"
        self.stamp = 0
        self.skipping = False

    def read(self, now=None):
        now = time.time() if now is None else now
        with self.path.open("rb") as f:
            size = os.fstat(f.fileno()).st_size
            if size < self.offset:
                self.reset()
            if size - self.offset > 8*1024*1024:
                self.reset()
                self.offset = size - 8*1024*1024
                self.skipping = True
            f.seek(self.offset)
            while f.tell() < size:
                start = f.tell()
                block = f.readline(min(size-start, 65536 if self.skipping else 256))
                if not block.endswith(b"\n") and f.tell() == size:
                    # Revisit an incomplete header when the writer flushes.
                    if not self.skipping and len(block) < 256:
                        break
                if not self.skipping:
                    m = HEADER.match(block)
                    if m:
                        kind = m[2].decode("ascii")
                        stamp = dt.datetime.fromisoformat(m[1].decode("ascii")).timestamp()
                        if stamp <= now+5 and stamp >= self.stamp:
                            if kind in KINDS:
                                self.state, self.stamp = KINDS[kind], stamp
                            elif kind in ACTIVITY and self.state == "running":
                                self.stamp = stamp
                self.skipping = not block.endswith(b"\n")
                self.offset = f.tell()
        if self.state == "running" and now-self.stamp >= 120:
            return "unknown"
        return self.state


def live_weather():
    # One fixed HTTPS destination, no credentials, no redirects or curl config.
    run = sp.run([str(Path(os.environ["SystemRoot"])/"System32/curl.exe"),
                  "-q","-fsS","--proto","=https","--max-filesize","131072",
                  "--connect-timeout","6","--max-time","15","https://wttr.in/?format=j2"],
                 capture_output=True, timeout=18, creationflags=sp.CREATE_NO_WINDOW)
    if run.returncode or len(run.stdout)>131072:
        raise ValueError("weather unavailable")
    return adapter.weather(json.loads(run.stdout))
