"""Install locally verified Watch206 speech assets without changing Codex settings."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

src = Path(__file__).resolve().parent
assets = src.parent / "local" / "asr-check"
dest = Path.home() / ".codex" / "watch206-mcp"
model = "sherpa-onnx-paraformer-zh-small-2024-03-09"
old = "A7BEAB03B14BA9B52536333DB3126E4A7C4EE8756E1F8E5989FA4D26BC7AD7E1"


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest().upper()


def install():
    live = dest / "bridge.py"
    backup = dest / "bridge.windows-asr.bak"
    if dest.resolve() != dest or live.resolve()!=live or sha(live)!=old:
        raise SystemExit("Unexpected installed bridge")
    for p in (backup, dest/"paraformer", dest/"paraformer_local.py"):
        if p.exists() or p.is_symlink():
            raise SystemExit("Existing file: "+p.name)
    for name,h in [("model.int8.onnx","3EF6C19369B912F7CAF3CEF8E545C5CCD1A33D9D7EC792A46668DC41C4B229EC"),
                   ("tokens.txt","4B2D964E18B9CF139B473003B6698FB2ED9A2A5EC55B93DAA677B28F578897AA")]:
        if sha(assets/model/name)!=h: raise SystemExit("Model changed")
    with tempfile.TemporaryDirectory(dir=dest) as folder:
        tmp=Path(folder)
        for name in ("bridge.py","paraformer_local.py","upstream/watch_queue.py"):
            (tmp/name).parent.mkdir(exist_ok=True)
            shutil.copyfile(src/name,tmp/name)
        for name in ("sherpa_onnx","sherpa_onnx-2.0.4.dist-info","sherpa_onnx_core-2.0.4.dist-info"):
            shutil.copytree(assets/"lib"/name,tmp/"paraformer/lib"/name,
                            ignore=shutil.ignore_patterns("__pycache__","*.lib","include"))
        shutil.copytree(assets/model,tmp/"paraformer"/model,ignore=shutil.ignore_patterns("test_wavs"))
        subprocess.run([sys.executable,"-I","-B","-X","utf8","-c",TEST,str(tmp),str(assets/model)],timeout=65,check=True)
        if sha(live)!=old: raise SystemExit("Bridge changed during tests")
        with backup.open("xb") as f: f.write(live.read_bytes())
        if sha(backup)!=old: raise SystemExit("Backup mismatch")
        (tmp/"paraformer").rename(dest/"paraformer")
        (tmp/"paraformer_local.py").rename(dest/"paraformer_local.py")
        os.replace(tmp/"bridge.py",live)
    print("Installed Paraformer",sha(live))


TEST = """
import sys,wave,time
from pathlib import Path
sys.path.insert(0,sys.argv[1])
import bridge
b=time.monotonic()
bridge.warmup()
bridge._asr_loaded.result(timeout=30)
print("Engine loaded in",round(time.monotonic()-b,2),"seconds",flush=True)
for i,required in enumerate(('研究','金融')):
    with wave.open(str(Path(sys.argv[2])/'test_wavs'/f'{i}.wav'),'rb') as f:
        x=f.readframes(160000)
    t=time.monotonic()
    s=bridge.dictate(x,8)
    assert required in s
    print("Sample",i,len(s),"characters in",round(time.monotonic()-t,2),"seconds",flush=True)
assert not bridge.dictate(bytes(32000),8)
assert bridge.permission({})=={}
"""

if __name__=="__main__":
    install()
