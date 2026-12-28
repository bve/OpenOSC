#!/usr/bin/env python3
"""scripts/nixie_font.py: the checked-in Nixie fonts are the ones the script draws, every glyph stays in
its advance cell and line, and the unlit cathode stack holds every numeral.

  python3 -m unittest discover -s scripts/tests
"""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import nixie_font  # noqa: E402


class NixieFont(unittest.TestCase):
    def test_checked_in_fonts_are_current(self):
        self.assertEqual(0, nixie_font.main(["--check"]))

    def test_glyphs_stay_in_their_cells(self):
        for size, (line_height, base_line, digit, point, _) in nixie_font.SIZES.items():
            for code in nixie_font.CODES:
                rows, width, height, x, y = nixie_font.glyph(code, size)
                if code == 0x20:
                    self.assertEqual([], rows)
                    continue
                advance = (point if chr(code) in ".," else digit) // 16
                with self.subTest(size=size, code=hex(code)):
                    self.assertTrue(width and height)
                    self.assertGreaterEqual(x, 0)
                    self.assertLessEqual(x + width, advance)
                    self.assertGreaterEqual(y, -base_line)
                    self.assertLessEqual(y + height, line_height - base_line)

    def test_marks_are_as_wide_as_the_minus(self):
        # One advance for every glyph but the point and the comma: an indicator's mark takes the minus's place.
        self.assertTrue({0x2B, 0x2D, 0x7E, 0x2212, nixie_font.GHOST} <= set(nixie_font.CODES))
        self.assertEqual(sorted(nixie_font.CODES), nixie_font.CODES)  # The sparse character map is searched.

    def test_the_stack_holds_every_numeral(self):
        for size in nixie_font.SIZES:
            rows, width, height, x, y = nixie_font.glyph(nixie_font.GHOST, size)
            stack = {(x + column, y + height - 1 - row) for row, line in enumerate(rows) for column, v in enumerate(line) if v}
            for digit in "0123456789":
                lit_rows, _, lit_height, lit_x, lit_y = nixie_font.glyph(ord(digit), size)
                lit = {(lit_x + column, lit_y + lit_height - 1 - row)
                       for row, line in enumerate(lit_rows) for column, v in enumerate(line) if v == 15}
                with self.subTest(size=size, digit=digit):
                    self.assertTrue(lit)
                    self.assertTrue(lit <= stack)


if __name__ == "__main__":
    unittest.main()
