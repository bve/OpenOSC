#pragma once
#include "lvgl.h"
#include "openosc/settings/theme.hpp"

namespace openosc::ui {
// The generator screen's four chips (wave, level or duty, amplitude, offset): a small caption over
// the value, on the theme's panel colour. Placed in the frequency block, under its digits.
class GeneratorChips {
public:
    static constexpr unsigned Count = 4;
    void create(lv_obj_t *parent);
    void colors(const Theme &theme);
    void place(int x, int y, int width, int height);
    void visible(bool shown);
    // One chip's caption and value (UTF-8 text, copied).
    void set(unsigned chip, const char *caption, const char *value);

private:
    lv_obj_t *box_[Count]{}, *caption_[Count]{}, *value_[Count]{};
};
} // namespace openosc::ui
