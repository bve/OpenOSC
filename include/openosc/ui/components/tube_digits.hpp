#pragma once
#include "lvgl.h"

namespace openosc::ui {
// The Panaplex reading face: slanted seven segments, the unlit ones faint. Its sizes are LVGL fonts
// whose glyphs are drawn from strokes, with no bitmaps in flash (GitHub #732, after OTLamp's PR #731).
// Large digits are 68 px high, small ones 52 px; a sign, five digits and a point fill the DMM's
// reading box. The other gas-discharge face is NixieDigits.
class TubeDigits {
public:
    static const lv_font_t PanaplexLarge, PanaplexSmall;
    static constexpr uint32_t Neon = 0xf59e0b; // Both faces' colour over the Dark base colours.
    // One of these sizes: its glow reaches up to 3 px out of a glyph's advance.
    static bool glows(const lv_font_t *font) { return font == &PanaplexLarge || font == &PanaplexSmall; }
};
} // namespace openosc::ui
