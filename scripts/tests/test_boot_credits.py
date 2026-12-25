"""Small host regression for generated boot credits; not part of firmware builds."""
import json
from pathlib import Path
import subprocess
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import boot_splash as boot  # noqa: E402


class BootCreditsTest(unittest.TestCase):
    def test_generated_renderer_matches_reference(self):
        assets = ROOT / "config" / "boot_splash"
        # One name per group makes shuffled order deterministic; include an empty
        # group, a supported non-ASCII glyph, repeated letters, and truncation.
        scenarios = [(("MüllerMMMMMMMMMMMMMMMMMMMM",), ("Nikonist",)), (("A",), ()), ((), ())]
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            config = tmp / "config"
            config.mkdir()
            shutil.copytree(assets, config / "boot_splash")
            for groups in scenarios:
                with self.subTest(groups=groups):
                    (config / "boot_credits.json").write_text(json.dumps(dict(zip(("contributors", "donors"), groups))), encoding="utf-8")
                    boot.generate(tmp, tmp / "generated.hpp", True)
                    background = boot.compose(assets, ((), ()))
                    expected = boot.compose(assets, groups)
                    (tmp / "fixture.hpp").write_text(boot.array("Background", "uint16_t", background, 4) + boot.array("Expected", "uint16_t", expected, 4))
                    (tmp / "main.cpp").write_text(r'''
#include <cstdint>
#include "openosc/display/boot_splash.hpp"
#include "openosc/display/boot_credits.hpp"
#include "generated.hpp"
using namespace openosc::boot_splash;
#include "fixture.hpp"
int main() {
    uint16_t frame[320 * 240];
    for (unsigned i = 0; i < 320 * 240; ++i) frame[i] = Background[i];
    uint32_t seed = 123;
    for (const auto &group : Credits)
        drawCredits<CreditSlots>(group, frame, seed, CreditColumns, CreditColumnWidth,
                                 CreditRowStride, CreditGlyphs, CreditGlyphMasks,
                                 CreditWidth, CreditBaseline, CreditInset, CreditPitch, CreditInk);
    for (unsigned i = 0; i < 320 * 240; ++i) if (frame[i] != Expected[i]) return 1;
}
''')
                    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic-errors", "-I", str(ROOT / "include"), "-I", str(tmp), str(tmp / "main.cpp"), "-o", str(tmp / "test")], check=True, capture_output=True)
                    subprocess.run([str(tmp / "test")], check=True)

    def test_invalid_glyph_data_is_rejected(self):
        glyphs = boot.credit_font(ROOT / "config" / "boot_splash")
        with self.assertRaisesRegex(ValueError, "unsupported character"):
            boot.glyph_credits([("\U0010ffff",)], glyphs)
        broken = dict(glyphs)
        broken["A"] = (12, 0, -129, 1, 1, "01")
        with self.assertRaisesRegex(ValueError, "invalid boot credit glyph"):
            boot.glyph_credits([("A",)], broken)


if __name__ == "__main__":
    unittest.main()
