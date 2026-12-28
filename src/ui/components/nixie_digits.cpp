#include "openosc/ui/components/nixie_digits.hpp"
#include "openosc/ui/fonts.hpp"

namespace openosc::ui {
bool NixieDigits::has(const lv_font_t *font) {
    return font == &openosc_nixie_80 || font == &openosc_nixie_72 || font == &openosc_nixie_64 || font == &openosc_nixie_52;
}
void NixieDigits::attach(lv_obj_t *label) {
    lv_obj_add_event_cb(label, [](lv_event_t *event) {
        auto *self = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
        const auto *font = lv_obj_get_style_text_font(self, LV_PART_MAIN);
        if (!has(font)) return;
        lv_draw_letter_dsc_t letter;
        lv_draw_letter_dsc_init(&letter);
        letter.font = font;
        letter.unicode = Cathodes;
        letter.color = lv_obj_get_style_text_color(self, LV_PART_MAIN);
        letter.opa = UnlitOpacity;
        lv_area_t content;
        lv_obj_get_content_coords(self, &content);
        auto *layer = lv_event_get_layer(event);
        const char *text = lv_label_get_text(self);
        uint32_t index = 0; // Characters, not bytes (lv_label_get_letter_pos).
        for (const char *c = text; *c; ++c) {
            if ((uint8_t(*c) & 0xC0) == 0x80) continue; // A UTF-8 continuation byte.
            if (*c >= '0' && *c <= '9') {
                lv_point_t at;
                lv_label_get_letter_pos(self, index, &at);
                // lv_draw_letter takes the glyph's pivot, the middle of its advance on the base line.
                const lv_point_t point{content.x1 + at.x + lv_font_get_glyph_width(font, '0', 0) / 2,
                                       content.y1 + at.y + font->line_height - font->base_line};
                lv_draw_letter(layer, &letter, &point);
            }
            ++index;
        }
    }, LV_EVENT_DRAW_MAIN_BEGIN, nullptr);
}
} // namespace openosc::ui
