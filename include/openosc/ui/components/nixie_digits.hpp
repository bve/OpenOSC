#pragma once
#include "lvgl.h"

namespace openosc::ui {
// The Nixie reading face (GitHub #351): the digits of an IN-12 or IN-14 tube. Each numeral is a thin
// cathode wire with its glow, and behind every lit one stands the dim stack of the tube's ten cathodes,
// as in a real tube. The four sizes are bitmap fonts in the Segment face's metrics
// (scripts/nixie_font.py), so both faces lay out alike.
class NixieDigits {
public:
    static constexpr uint32_t Cathodes = 0xE000;         // The fonts' glyph of all ten numerals, unlit.
    static constexpr lv_opa_t UnlitOpacity = LV_OPA_20;  // Of the reading's own colour.
    // One of the face's sizes. It has an indicator tube's + and ~, each as wide as the minus.
    static bool has(const lv_font_t *font);
    // Once per label: while its font is one of the face's sizes, the cathode stack is drawn behind
    // every digit. With any other font (a fallback size, another face) nothing is drawn.
    static void attach(lv_obj_t *label);
};
} // namespace openosc::ui
