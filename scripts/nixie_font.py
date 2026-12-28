#!/usr/bin/env python3
"""Generate the Nixie reading face: src/ui/fonts/nixie_{52,64,72,80}.c, drawn by this script (no font file).

  python3 scripts/nixie_font.py          # write the four sizes
  python3 scripts/nixie_font.py --check  # fail when a checked-in file differs from what this script writes

Each digit is a thin cathode stroke in the style of IN-12/IN-14 tubes, with a soft glow baked into the
4 bpp alpha around it. The metrics are the Segment face's at each size (line height, base line, the
advances of digits, '.' and ','), so MeterReading::showRow lays both faces out alike. Every glyph stays
inside its advance cell and its line box: the reading label is sized to exactly that and clips the rest.
'+' and '~' are the indicator tube's marks, as wide as the minus.

U+E000 is the unlit cathode stack: all ten digits overlaid, stroke only. NixieDigits draws it behind each
lit digit (dimmed) when the reading uses this face.

The bitmaps are stored as LVGL RLE (LV_USE_FONT_COMPRESSED), like the other reading faces.
"""
import argparse
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compress_dmm_fonts import decode, encode  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "src/ui/fonts"

# The Segment face's metrics: (size, line height, base line, digit advance, '.'/',' advance) in px * 16
# for the advances, and the digit height in px (the box above the base line).
SIZES = {80: (72, 8, 680, 260, 58), 72: (65, 7, 612, 234, 52), 64: (58, 6, 544, 208, 49), 52: (47, 5, 432, 192, 40)}
GHOST = 0xE000
CODES = [0x20, 0x2B, 0x2C, 0x2D, 0x2E, *range(0x30, 0x3A), 0x4C, 0x4F, 0x7E, 0x2212, GHOST]


def arc(cx, cy, rx, ry, start, end, steps=48):
    """An elliptic arc from `start` to `end` degrees (counter-clockwise when end > start) as points."""
    return [(cx + rx * math.cos(math.radians(start + (end - start) * i / steps)),
             cy + ry * math.sin(math.radians(start + (end - start) * i / steps))) for i in range(steps + 1)]


def flip(path):
    return [(1 - x, 1 - y) for x, y in path]


# Every digit as polylines in a unit box: x 0..1 across the digit's width, y 0..1 up its height.
def six():
    bowl = arc(0.5, 0.31, 0.5, 0.31, 0, 360, 64)
    stem = arc(1.02, 0.31, 1.02, 0.67, 180, 108, 32)
    return [bowl, stem]


DIGITS = {
    "0": [arc(0.5, 0.5, 0.5, 0.5, 0, 360, 72)],
    "1": [[(0.56, 0.0), (0.56, 1.0), (0.26, 0.82)]],
    "2": [arc(0.5, 0.72, 0.5, 0.28, 165, -38, 40) + [(0.0, 0.0), (1.0, 0.0)]],
    "3": [[(0.04, 1.0), (0.96, 1.0), (0.42, 0.6)] + arc(0.5, 0.3, 0.5, 0.3, 100, -155, 48)],
    "4": [[(0.74, 0.0), (0.74, 1.0), (0.0, 0.3), (1.0, 0.3)]],
    "5": [[(0.92, 1.0), (0.14, 1.0), (0.08, 0.56)] + arc(0.5, 0.32, 0.5, 0.32, 140, -150, 48)],
    "6": six(),
    "7": [[(0.0, 1.0), (1.0, 1.0), (0.34, 0.0)]],
    "8": [arc(0.5, 0.76, 0.42, 0.24, 0, 360, 56), arc(0.5, 0.27, 0.5, 0.27, 0, 360, 64)],
    "9": [flip(p) for p in six()],
}
SIGNS = {
    "-": [[(0.12, 0.5), (0.88, 0.5)]],
    "+": [[(0.12, 0.5), (0.88, 0.5)], [(0.5, 0.12), (0.5, 0.88)]],
    "L": [[(0.08, 1.0), (0.08, 0.0), (0.92, 0.0)]],
    "O": [arc(0.5, 0.5, 0.5, 0.5, 0, 360, 72)],
    "~": [[(0.12 + 0.76 * i / 32, 0.5 - 0.2 * math.sin(2 * math.pi * i / 32)) for i in range(33)]],
}


def segments(paths, x0, y0, width, height):
    out = []
    for path in paths:
        points = [(x0 + x * width, y0 + y * height) for x, y in path]
        out += [(points[i], points[i + 1]) for i in range(len(points) - 1)]
    return out


def distance(px, py, segs):
    best = 1e9
    for (ax, ay), (bx, by) in segs:
        dx, dy = bx - ax, by - ay
        length = dx * dx + dy * dy
        t = 0.0 if length == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / length))
        ex, ey = ax + t * dx - px, ay + t * dy - py
        d = ex * ex + ey * ey
        if d < best:
            best = d
    return math.sqrt(best)


def render(segs, cell, top, bottom, stroke, glow, dots=()):
    """Alpha 0..15 for each pixel of the cell (x 0..cell-1) and the line box (y top..bottom-1, y up)."""
    rows = []
    half = stroke / 2
    for y in range(top - 1, bottom - 1, -1):
        row = []
        for x in range(cell):
            px, py = x + 0.5, y + 0.5
            d = distance(px, py, segs) if segs else 1e9
            for cx, cy, r in dots:
                d = min(d, max(0.0, math.hypot(px - cx, py - cy) - r + half))
            core = max(0.0, min(1.0, half - d + 0.5))
            halo = 0.42 * math.exp(-((max(0.0, d - half) / glow) ** 2)) if glow else 0.0
            row.append(int(round(15 * max(core, halo))))
        rows.append(row)
    return rows


def crop(rows, top):
    """The tight box of the non-zero alpha: (bitmap rows, box_w, box_h, ofs_x, ofs_y)."""
    ys = [i for i, r in enumerate(rows) if any(r)]
    if not ys:
        return [], 0, 0, 0, 0
    xs = [x for r in rows for x, v in enumerate(r) if v]
    x1, x2, y1, y2 = min(xs), max(xs), ys[0], ys[-1]
    box = [r[x1:x2 + 1] for r in rows[y1:y2 + 1]]
    # Row 0 is pixel row top-1; the box's lowest row is (top - 1 - y2), its bottom edge ofs_y.
    return box, x2 - x1 + 1, y2 - y1 + 1, x1, top - 1 - y2


def glyph(code, size):
    line_height, base_line, digit_adv, point_adv, height = SIZES[size]
    top, bottom = line_height - base_line, -base_line
    stroke = max(2.0, height * 0.058)
    glow = height * 0.055
    char = chr(code)
    cell = (point_adv if char in ".," else digit_adv) // 16
    width = height * 0.5
    x0 = (cell - width) / 2
    if code == 0x20:
        return [], 0, 0, 0, 0
    if code == GHOST:  # Every cathode, unlit: no glow, a thinner stroke.
        segs = [s for paths in DIGITS.values() for s in segments(paths, x0, 0, width, height)]
        return crop(render(segs, cell, top, bottom, stroke * 0.8, 0), top)
    if char in DIGITS:
        segs = segments(DIGITS[char], x0, 0, width, height)
    elif char in SIGNS or code == 0x2212:
        paths = SIGNS["-" if code == 0x2212 else char]
        w = width * (1.1 if char == "O" else 1.0)
        segs = segments(paths, (cell - w) / 2, 0, w, height) if char in "LO" else \
            segments(paths, x0, height * 0.25, width, height * 0.5)
    elif char == ".":
        radius = stroke * 0.9
        return crop(render([], cell, top, bottom, stroke, glow, [(cell / 2, radius + 1, radius)]), top)
    elif char == ",":
        radius = stroke * 0.9
        tail = segments([[(0.5, 0.0), (0.3, -0.12)]], 0, radius + 1, cell, height)
        return crop(render(tail, cell, top, bottom, stroke, glow, [(cell / 2, radius + 1, radius)]), top)
    else:
        raise ValueError(char)
    return crop(render(segs, cell, top, bottom, stroke, glow), top)


def emit(size):
    line_height, base_line, digit_adv, point_adv, _ = SIZES[size]
    out = ["/*******************************************************************************",
           f" * Size: {size} px, Bpp: 4, LVGL RLE. Nixie tube digits drawn by scripts/nixie_font.py (no font file).",
           " ******************************************************************************/",
           '#include "lvgl.h"', "", "static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {"]
    dsc = ["    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */"]
    index = 0
    for code in CODES:
        rows, w, h, ox, oy = glyph(code, size)
        out.append(f"    /* U+{code:04X} */")
        pixels = [v for r in rows for v in r]
        data = encode(pixels, w, h) if pixels else b""
        if decode(data, w, h) != pixels:
            raise ValueError(f"U+{code:04X} at {size} px does not survive the RLE")
        for i in range(0, len(data), 16):
            out.append("    " + " ".join(f"0x{b:02x}," for b in data[i:i + 16]))
        adv = point_adv if chr(code) in ".," else digit_adv
        dsc.append(f"    {{.bitmap_index = {index}, .adv_w = {adv}, .box_w = {w}, .box_h = {h}, .ofs_x = {ox}, .ofs_y = {oy}}}")
        index += len(data)
    out.append("    0x00,")  # LVGL's bit reader may read one byte past the last glyph.
    index += 1
    out += ["};", "", "static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {", ",\n".join(dsc), "};", ""]
    offsets = ", ".join(f"0x{c - 0x20:x}" for c in CODES)
    span = CODES[-1] - 0x20 + 1
    out += [f"static const uint16_t unicode_list_0[] = {{{offsets}}};", "",
            "static const lv_font_fmt_txt_cmap_t cmaps[] = {",
            f"    {{.range_start = 32, .range_length = {span}, .glyph_id_start = 1, .unicode_list = unicode_list_0, "
            f".glyph_id_ofs_list = NULL, .list_length = {len(CODES)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}}", "};", "",
            "static const lv_font_fmt_txt_dsc_t font_dsc = {",
            "    .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps, .kern_dsc = NULL,",
            "    .kern_scale = 0, .cmap_num = 1, .bpp = 4, .kern_classes = 0, .bitmap_format = 1,", "};", "",
            f"const lv_font_t openosc_nixie_{size} = {{",
            "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,",
            f"    .line_height = {line_height}, .base_line = {base_line}, .subpx = LV_FONT_SUBPX_NONE,",
            "    .underline_position = -5, .underline_thickness = 4, .dsc = &font_dsc, .fallback = NULL, .user_data = NULL,",
            "};", ""]
    return "\n".join(out), index


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="fail when a checked-in file is stale")
    args = parser.parse_args(argv)
    stale = []
    for size in SIZES:
        text, bytes_ = emit(size)
        path = OUTPUT / f"nixie_{size}.c"
        if args.check:
            if not path.exists() or path.read_text() != text:
                stale.append(path.name)
        else:
            path.write_text(text)
            print(f"{path.relative_to(ROOT)}: {bytes_} bitmap bytes")
    if stale:
        print("stale: " + ", ".join(stale) + " (run python3 scripts/nixie_font.py)")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
