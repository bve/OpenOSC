#pragma once
#include "lvgl.h"

namespace openosc::ui {

extern const lv_font_t openosc_panaplex_80;
extern const lv_font_t openosc_panaplex_56;
extern const lv_font_t openosc_nixie_80;
extern const lv_font_t openosc_nixie_56;

bool is_retro_font(const lv_font_t *font);
void attach_retro_renderer(lv_obj_t *label);
void set_nixie_prefix_mode(int mode);
bool is_nixie_prefix_active();
void set_retro_compact(bool compact);
bool is_retro_compact();

} // namespace openosc::ui