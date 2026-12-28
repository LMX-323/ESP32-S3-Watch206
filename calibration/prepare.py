"""Subset the two larger fonts and reuse the desktop LVGL task estimator."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]


def subset(name, text):
    src = (ROOT / "ui" / (name + ".c")).read_text(encoding="utf-8")
    if "Bpp: 4" not in src or ".bitmap_format = 0" not in src:
        raise ValueError("Requires uncompressed 4-bit fonts")
    bitmap = src.split("glyph_bitmap[] = {")[1].split("};")[0]
    chars = [chr(int(n, 16)) for n in re.findall(r"/\* U\+([0-9A-Fa-f]+) ", bitmap)]
    bits = bytes(int(n, 16) for n in re.findall(r"0x([0-9a-fA-F]+)", bitmap))
    glyphs = re.findall(r"\{\.bitmap_index = (\d+), ([^}]+)\}", src)[1:]
    if len(chars) != len(glyphs):
        raise ValueError("Unexpected glyph ordering")
    out = bytearray()
    desc = ["{0}"]
    wanted = sorted(set(text))
    for ch in wanted:
        i = chars.index(ch)
        start, meta = glyphs[i]
        end = int(glyphs[i+1][0]) if i+1 < len(chars) else len(bits)
        w, h = map(int, re.findall(r"\.box_[wh] = (\d+)", meta))
        if end-int(start) != (w*h+1)//2:
            raise ValueError(f"Bad bitmap length for {ch!r}")
        desc.append("{.bitmap_index=" + str(len(out)) + ", " + meta + "}")
        out.extend(bits[int(start):end])
    height = int(re.search(r"\.line_height = (\d+)", src)[1])
    baseline = int(re.search(r"\.base_line = (\d+)", src)[1])
    values = [ord(ch) - ord(wanted[0]) for ch in wanted]
    return f"""
static const uint8_t {name}_bits[] = {{{','.join(map(str, out))}}};
static const uint16_t {name}_codes[] = {{{','.join(map(str, values))}}};
static const lv_font_fmt_txt_glyph_dsc_t {name}_desc[] = {{{','.join(desc)}}};
static const lv_font_fmt_txt_cmap_t {name}_map = {{
    .range_start={ord(wanted[0])}, .range_length={values[-1]+1}, .glyph_id_start=1,
    .unicode_list={name}_codes, .list_length={len(wanted)}, .type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY
}};
static lv_font_fmt_txt_dsc_t {name}_fmt = {{
    .glyph_bitmap={name}_bits, .glyph_dsc={name}_desc, .cmaps=&{name}_map, .cmap_num=1, .bpp=4
}};
const lv_font_t {name} = {{
    .get_glyph_dsc=lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
    .line_height={height}, .base_line={baseline}, .dsc=&{name}_fmt
}};
"""


def estimator():
    src = (ROOT / "sim/timing.inc").read_text(encoding="utf-8")
    compact = "".join(src.split())
    for token in ("DMA_ROWS=38", "perf.cycles=24000;", "(perf.cycles+3ull*n+4800)*perf.cpu_scale",
                  "+239999)/240000"):
        if token not in compact:
            raise ValueError("Review the simulator CPU model before rebuilding")
    start = src.index("static int32_t (*sw_evaluate)")
    end = src.index("static void start_frame(", start)
    return src[start:end]


if __name__ == "__main__":
    header = subset("watch_22", "12月24日 周四Wi-Fi蓝牙勿扰省电今日活动计时器消息闹钟秒表番茄钟月历表盘管理")
    header += subset("dial_126", "10:28")
    Path(sys.argv[1]).write_text(header + estimator(), encoding="utf-8")
