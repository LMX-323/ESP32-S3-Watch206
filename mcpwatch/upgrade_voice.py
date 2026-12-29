"""Optional local update of the known MCP1 installation. No config or trust edits."""
from hashlib import sha256
from pathlib import Path
import shutil
import os

SOURCE = Path(__file__).resolve().parent
DEST = Path.home()/".codex"/"watch206-mcp"
OLD = "4517F5E8BDBD891064A51E5BB81124280DA554381F53290628D6B352D371ED0D"


def update():
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    if DEST.is_symlink() or DEST.resolve()!=DEST:
        raise SystemExit("Unexpected installation directory")
    bridge = DEST/"bridge.py"
    backup = DEST/"bridge.mcp1.bak"
    program = DEST/"Dictate.exe"
    pending = DEST/"bridge.mcp2.tmp"
    if not bridge.is_file() or bridge.is_symlink() or sha256(bridge.read_bytes()).hexdigest().upper()!=OLD:
        raise SystemExit("MCP1 missing or modified, stopped")
    if any(path.exists() for path in (backup,program,pending)):
        raise SystemExit("Existing backup or update; stopped")
    for src,dst in [(bridge,backup),(SOURCE/"Dictate.exe",program),(SOURCE/"bridge.py",pending)]:
        with src.open("rb") as f,dst.open("xb") as w:
            shutil.copyfileobj(f,w)
        if src.read_bytes()!=dst.read_bytes():
            raise SystemExit("Copy check failed")
    if bridge.read_bytes()!=backup.read_bytes():
        raise SystemExit("Bridge changed during update, stopped")
    os.replace(pending,bridge)
    print("Watch206 voice installed. MCP1 backup kept. No Codex settings changed.")


if __name__=="__main__":
    update()
