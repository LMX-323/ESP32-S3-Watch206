"""Offline 16 kHz mono PCM to UTF-8. No device access, files of speech, or network."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
ASSETS = ROOT / "paraformer"
if not ASSETS.exists() and ROOT.name == "mcpwatch":
    ASSETS = ROOT.parent / "local" / "asr-check"
MODEL = ASSETS / "sherpa-onnx-paraformer-zh-small-2024-03-09"


def load_engine():
    sys.path.insert(0, str(ASSETS / "lib"))
    import sherpa_onnx
    return sherpa_onnx.OfflineRecognizer.from_paraformer(
        paraformer=str(MODEL / "model.int8.onnx"), tokens=str(MODEL / "tokens.txt"),
        num_threads=3, provider="cpu")


def transcribe(pcm, engine):
    if not 12800 <= len(pcm) <= 320000 or len(pcm) % 2:
        raise ValueError("Invalid audio length")
    import numpy as np
    samples = np.frombuffer(pcm, dtype="<i2").astype(np.float32) / 32768
    if np.max(np.abs(samples)) < 0.0005:
        return ""
    stream = engine.create_stream()
    stream.accept_waveform(16000, samples)
    engine.decode_stream(stream)
    return " ".join(stream.result.text.split())


if __name__ == "__main__":
    sys.stdout.buffer.write(transcribe(sys.stdin.buffer.read(320001), load_engine()).encode("utf8"))
