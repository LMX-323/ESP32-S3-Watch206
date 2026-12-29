"""Prepare the static Inter instances consumed by the two LVGL font scripts."""

from hashlib import sha256
from pathlib import Path
from urllib.request import urlopen

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont


LOCAL = Path(__file__).resolve().parents[1] / "local"
SOURCE = LOCAL / "InterVariable.ttf"
URL = "https://raw.githubusercontent.com/rsms/inter/v4.1/docs/font-files/InterVariable.ttf"
SHA256 = "4989b125924991b90d05b2d16e0e388c48f7d5bb8b30539bbf9c755278d0ccaf"


def instance(name, weight, optical_size):
    font = TTFont(SOURCE, recalcTimestamp=False)
    # lv_font_conv reads the Unicode map without OpenType shaping. Select Inter's
    # tabular figures and vertically centered colon before rasterizing the font.
    cmap = font.getBestCmap()
    glyphs = {c: cmap[c] + ".tf" for c in range(ord("0"), ord("9") + 1)}
    glyphs[ord(":")] = "colon.case.tf"
    # The full-height bar alone adds up to 5 px to every LVGL line.
    glyphs[ord("|")] = "pipe"
    for table in font["cmap"].tables:
        if table.isUnicode():
            table.cmap.update(glyphs)
    keep = subset.Subsetter()
    keep.populate(unicodes=[*range(32, 127), 0xB0])
    keep.subset(font)
    instantiateVariableFont(font, {"wght": weight, "opsz": optical_size}, inplace=True)
    font.save(LOCAL / f"Inter-{name}.ttf")


if __name__ == "__main__":
    LOCAL.mkdir(exist_ok=True)
    if SOURCE.exists():
        data = SOURCE.read_bytes()
    else:
        with urlopen(URL, timeout=60) as response:
            data = response.read()
    if sha256(data).hexdigest() != SHA256:
        raise SystemExit(f"Unexpected Inter v4.1 font at {SOURCE}")
    if not SOURCE.exists():
        SOURCE.write_bytes(data)
    instance("Display", 540, 32)
    instance("Medium", 500, 18)
    instance("Semibold", 650, 14)
