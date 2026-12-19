#include "openosc/ui/components/generator_chips.hpp"
#include "openosc/ui/components/elements.hpp"

namespace openosc::ui {
void GeneratorChips::create(lv_obj_t *parent) {
    for (unsigned i = 0; i < Count; ++i) {
        box_[i] = lv_obj_create(parent);
        lv_obj_remove_style_all(box_[i]);
        lv_obj_set_scrollable(box_[i], false);
        lv_obj_set_style_radius(box_[i], 5, 0);
        lv_obj_set_style_bg_opa(box_[i], LV_OPA_COVER, 0);
        caption_[i] = Elements::label(box_[i], "", 6, 0);
        value_[i] = Elements::label(box_[i], "", 6, 12);
        lv_obj_set_style_text_font(caption_[i], Elements::font(11), 0);
        lv_obj_set_style_text_font(value_[i], Elements::font(12), 0);
        lv_label_set_long_mode(caption_[i], LV_LABEL_LONG_MODE_DOTS);
        lv_label_set_long_mode(value_[i], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_hidden(box_[i], true);
    }
}
void GeneratorChips::colors(const Theme &theme) {
    for (unsigned i = 0; i < Count; ++i) {
        if (!box_[i]) continue;
        lv_obj_set_style_bg_color(box_[i], lv_color_hex(theme.panel), 0);
        lv_obj_set_style_text_color(caption_[i], lv_color_hex(theme.muted), 0);
        lv_obj_set_style_text_color(value_[i], lv_color_hex(theme.foreground), 0);
    }
}
void GeneratorChips::place(int x, int y, int width, int height) {
    constexpr int Gap = 4;
    const int each = (width - int(Count - 1) * Gap) / int(Count);
    for (unsigned i = 0; i < Count; ++i) {
        if (!box_[i]) continue;
        lv_obj_set_pos(box_[i], x + int(i) * (each + Gap), y);
        lv_obj_set_size(box_[i], each, height);
        lv_obj_set_size(caption_[i], each - 8, 12);
        lv_obj_set_size(value_[i], each - 8, 14);
        lv_obj_set_hidden(box_[i], false);
    }
}
void GeneratorChips::visible(bool shown) {
    for (auto *box : box_) if (box) lv_obj_set_hidden(box, !shown);
}
void GeneratorChips::set(unsigned chip, const char *caption, const char *value) {
    if (chip >= Count || !box_[chip]) return;
    Elements::setText(caption_[chip], caption);
    Elements::setText(value_[chip], value);
}
} // namespace openosc::ui
