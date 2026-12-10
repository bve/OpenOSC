#!/usr/bin/env python3
"""The code points LVGL's Arabic/Persian shaper (LV_USE_ARABIC_PERSIAN_CHARS) emits.

At draw time vendor/lvgl's lv_text_ap.c maps each Arabic-block letter to one of its
Arabic Presentation Forms (plus the lam-alef ligatures), so a locale that uses the
Arabic script is drawn with presentation-form code points, never base letters. The
font builds and the resident/pack split therefore have to follow the shaper's table.
Parsing the vendored C table keeps this exact for whatever LVGL the tree vendors.
"""
import re
from pathlib import Path

LVGL = Path(__file__).resolve().parents[1] / "vendor" / "lvgl" / "src" / "misc" / "lv_text_ap.c"
ROW = re.compile(r"\{(\d+), (0x[0-9A-Fa-f]+), (-?\d+), (-?\d+), (-?\d+),\s*\{(\d+), (\d+)\}\}")
# The lam-alef ligatures lv_text_lam_alef() produces (lam + alef variants).
LAM_ALEF = range(0xFEF5, 0xFEFD)
# Where Arabic-script letters live (ZWNJ and the like are not gate-worthy on their own).
ARABIC_BLOCK = range(0x0600, 0x0700)


def forms():
    """Every code point the shaper can emit, sorted; the table's base letters mapped to
    their isolated, end, beginning and middle forms, plus the lam-alef ligatures."""
    rows = ROW.findall(LVGL.read_text(encoding="utf-8"))
    if not rows:
        raise SystemExit(f"arabic_shaper: no ap_chars_map table in {LVGL}")
    emitted = set(LAM_ALEF)
    for _, end, beginning, middle, isolated, _, _ in rows:
        end = int(end, 16)
        emitted.add(end)
        for offset in (int(beginning), int(middle), int(isolated)):
            if offset:
                emitted.add(end + offset)
    return sorted(c for c in emitted if 0xFB50 <= c <= 0xFEFF)


def used(locales):
    """The shaper's forms the locales need: all of them when any locale text uses the
    Arabic block (which letters join depends on context, so the set is not split per
    language), none when no locale does (German, Chinese, ... build as before)."""
    for locale in locales:
        texts = [locale.name] + [text for entry in locale.entries.values() for text in entry.variants.values()]
        if any(0x0600 <= ord(ch) < 0x0700 for text in texts for ch in text):
            return forms()
    return []
