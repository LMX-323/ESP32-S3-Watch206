"""Offline verification only. Never opens a serial port."""
from pathlib import Path
import hashlib
import sys


def verify(first, second, size):
    if first.samefile(second):
        raise ValueError("two separate reads required")
    digests = []
    for path in (first, second):
        if path.stat().st_size != size:
            raise ValueError("unexpected flash length")
        with path.open("rb") as f:
            digests.append(hashlib.file_digest(f, "sha256").hexdigest())
    if digests[0] != digests[1]:
        raise ValueError("mismatched reads")
    if digests[0] in (hashlib.sha256(bytes([b])*size).hexdigest() for b in (0,255)):
        raise ValueError("blank flash")
    return digests[0]


if __name__ == "__main__":
    print(verify(Path(sys.argv[1]), Path(sys.argv[2]), 32*1024*1024))
