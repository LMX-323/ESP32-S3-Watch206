"""One-time installation for the local user's Codex. Never sets hook trust."""
from pathlib import Path
import json
import os
import shutil
import subprocess
import sys
import tomllib

SOURCE=Path(__file__).resolve().parent
HOME=Path.home()/".codex"
DEST=HOME/"watch206-mcp"
CONFIG=HOME/"config.toml"
HOOKS=HOME/"hooks.json"


def install():
    if Path(os.environ.get("CODEX_HOME",HOME)).resolve()!=HOME.resolve():
        raise SystemExit("Custom CODEX_HOME; no changes")
    original=CONFIG.read_bytes()
    config=tomllib.loads(original.decode("utf-8-sig"))
    if "watch" in config.get("mcp_servers",{}) or "hooks" in config or HOOKS.exists() or DEST.exists():
        raise SystemExit("Existing watch or hooks configuration. No changes.")
    args=["-I","-B","-X","utf8",str(DEST/"bridge.py")]
    cmd=subprocess.list2cmdline([sys.executable,*args,"permission"])
    entry={"type":"command","command":cmd,"timeout":65,"statusMessage":"Watch206"}
    hooks={"hooks":{"PermissionRequest":[{"hooks":[entry]}]}}
    server={"command":sys.executable,"args":args,"tool_timeout_sec":65}
    block="\n[mcp_servers.watch]\n"+"".join(f"{k} = {json.dumps(v,ensure_ascii=False)}\n" for k,v in server.items())
    updated=original+block.encode()
    check=tomllib.loads(updated.decode("utf-8-sig"))
    config.setdefault("mcp_servers",{})["watch"]=server
    if check!=config:
        raise SystemExit("Unexpected config delta")
    DEST.mkdir()
    (DEST/"upstream").mkdir()
    (DEST/"config.toml.before").write_bytes(original)
    for name in ("bridge.py","upstream/watch_queue.py","upstream/LICENSE"):
        shutil.copyfile(SOURCE/name,DEST/name)
    if (SOURCE/"Dictate.exe").is_file():
        shutil.copyfile(SOURCE/"Dictate.exe",DEST/"Dictate.exe")
    run=subprocess.run([sys.executable,*args,"permission"],input=b'{}',capture_output=True,timeout=5,check=True)
    if json.loads(run.stdout)!={}:
        raise SystemExit("Failed hook self check")
    if CONFIG.read_bytes()!=original or HOOKS.exists():
        raise SystemExit("Configuration changed during installation; stopped")
    tmp=DEST/"new.toml"
    tmp.write_bytes(updated)
    with HOOKS.open("x",encoding="utf8") as f:
        json.dump(hooks,f,ensure_ascii=False,indent=2)
    os.replace(tmp,CONFIG)
    assert json.loads(HOOKS.read_text("utf8"))==hooks and CONFIG.read_bytes()==updated
    print("Installed watch and PermissionRequest. Prior TOML saved; no trust or approval policy changes.")


if __name__=="__main__":
    install()
