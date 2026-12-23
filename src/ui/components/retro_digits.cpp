#include "openosc/ui/components/retro_digits.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace openosc::ui {
namespace {

constexpr uint32_t HEX_CORE_BRIGHT  = 0xF59E0B; // Głęboki bursztyn (identyczny z Amber)
constexpr uint32_t HEX_ION_INNER    = 0x865706; // Bliska poświata jonizacyjna
constexpr uint32_t HEX_ION_OUTER    = 0x362302; // Szeroka mgiełka zjonizowanego gazu
constexpr uint32_t HEX_PANAPLEX_OFF = 0x181001; // Wygaszony segment w tle (tylko Panaplex)

constexpr float PI_F = 3.14159265f;
static int g_nixie_prefix_mode = 0; // 0 = brak, 1 = '+', 2 = '~'
static bool g_retro_compact = false;

enum class RetroStyle { Panaplex, Nixie };

struct RetroFontMeta {
    RetroStyle style;
    int digit_w;
    int digit_h;
    int stroke;
    int advance;
    int slant;
};

struct RetroPalette {
    lv_color_t core;
    lv_color_t ion_inner;
    lv_color_t ion_outer;
    lv_color_t seg_off;
};

static RetroPalette resolve_palette(lv_obj_t *label) {
    lv_color_t c = lv_obj_get_style_text_color(label, LV_PART_MAIN);
    uint32_t rgb = (uint32_t(c.red) << 16) | (uint32_t(c.green) << 8) | uint32_t(c.blue);

    // Wykrywa domyślny jasnoszary kolor motywu ("Default") i przypisuje mu barwę Amber (0xF59E0B)
    int max_c = std::max({int(c.red), int(c.green), int(c.blue)});
    int min_c = std::min({int(c.red), int(c.green), int(c.blue)});
    bool is_theme_default_gray = (max_c > 170 && max_c < 252 && (max_c - min_c) < 30);

    if (is_theme_default_gray || rgb == 0xFFB238 || rgb == 0x1C1C1A) {
        c = lv_color_hex(HEX_CORE_BRIGHT);
    }

    auto scale_rgb = [](lv_color_t base, uint8_t pct) -> lv_color_t {
        return lv_color_make(
            uint8_t((uint16_t(base.red)   * pct) / 100),
            uint8_t((uint16_t(base.green) * pct) / 100),
            uint8_t((uint16_t(base.blue)  * pct) / 100)
        );
    };

    return {
        c,
        scale_rgb(c, 55), // Bliska poświata jonizacyjna
        scale_rgb(c, 22), // Zewnętrzna mgiełka gazu
        scale_rgb(c, 10)  // Wygaszony segment w tle (Panaplex)
    };
}

static void lv_fill_dot(lv_layer_t *layer, int cx, int cy, int radius, lv_color_t color) {
    if (radius <= 0) return;
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 0;
    dsc.radius = LV_RADIUS_CIRCLE;

    lv_area_t area{cx - radius, cy - radius, cx + radius, cy + radius};
    lv_draw_rect(layer, &dsc, &area);
}

static void lv_glow_line(lv_layer_t *layer, int x1, int y1, int x2, int y2, int width, lv_color_t color, bool round_ends = false) {
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.color = color;
    dsc.width = width;
    dsc.opa = LV_OPA_COVER;
    dsc.round_start = round_ends ? 1 : 0;
    dsc.round_end = round_ends ? 1 : 0;
    dsc.p1.x = x1;
    dsc.p1.y = y1;
    dsc.p2.x = x2;
    dsc.p2.y = y2;
    lv_draw_line(layer, &dsc);
}

static void lv_smooth_seg(lv_layer_t *layer, float x1, float y1, float x2, float y2, int radius, lv_color_t color) {
    float dx = x2 - x1;
    float dy = y2 - y1;
    float len = std::sqrt(dx * dx + dy * dy);
    int steps = int(len) + 1;
    for (int s = 0; s <= steps; ++s) {
        float t = float(s) / float(steps);
        int px = int(std::lround(x1 + dx * t));
        int py = int(std::lround(y1 + dy * t));
        lv_fill_dot(layer, px, py, radius, color);
    }
}

static void lv_smooth_arc(lv_layer_t *layer, float cx, float cy, float rx, float ry, float deg_start, float deg_end, int radius, lv_color_t color) {
    float span = std::fabs(deg_end - deg_start);
    int steps = int(span * 0.6f) + 14;
    for (int s = 0; s <= steps; ++s) {
        float deg = deg_start + ((deg_end - deg_start) * float(s)) / float(steps);
        float rad = deg * (PI_F / 180.0f);
        int px = int(std::lround(cx + rx * std::cos(rad)));
        int py = int(std::lround(cy + ry * std::sin(rad)));
        lv_fill_dot(layer, px, py, radius, color);
    }
}

static void lv_smooth_bezier(lv_layer_t *layer, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, int radius, lv_color_t color) {
    constexpr int steps = 48;
    for (int s = 0; s <= steps; ++s) {
        float t = float(s) / float(steps);
        float u = 1.0f - t;
        float tt = t * t;
        float uu = u * u;
        float uuu = uu * u;
        float ttt = tt * t;

        float px = uuu * x0 + 3.0f * uu * t * x1 + 3.0f * u * tt * x2 + ttt * x3;
        float py = uuu * y0 + 3.0f * uu * t * y1 + 3.0f * u * tt * y2 + ttt * y3;
        lv_fill_dot(layer, int(std::lround(px)), int(std::lround(py)), radius, color);
    }
}

/* =========================================================================
 * 1. SILNIK PANAPLEX (Z OBSŁUGĄ LITER 'O' ORAZ 'L' DLA OVERLOAD)
 * ========================================================================= */
static constexpr uint8_t PANAPLEX_MAP[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static void draw_panaplex_seg_pass(lv_layer_t *layer, int x1, int y1, int x2, int y2, int w, int pass, const RetroPalette &pal) {
    switch (pass) {
        case 0: lv_glow_line(layer, x1, y1, x2, y2, w,     pal.seg_off,   false); break;
        case 1: lv_glow_line(layer, x1, y1, x2, y2, w + 6, pal.ion_outer, true);  break;
        case 2: lv_glow_line(layer, x1, y1, x2, y2, w + 2, pal.ion_inner, true);  break;
        case 3: lv_glow_line(layer, x1, y1, x2, y2, w,     pal.core,      false); break;
    }
}

static void draw_panaplex_char(lv_layer_t *layer, int x, int y, char ch, const RetroFontMeta &m, const RetroPalette &pal) {
    int t = m.stroke;
    int half_t = t / 2;
    int w = m.digit_w - t;
    int full_h = m.digit_h - t;

    // Środkowy segment na 55% wysokości od dołu (45% od góry)
    int top_h = (full_h * 45) / 100;
    int bot_h = full_h - top_h;

    int s_top = m.slant;
    int s_mid = ((m.slant * bot_h) + (full_h / 2)) / full_h;
    int s_bot = 0;

    int bx = x + half_t;
    int by = y + half_t;

    if (ch == '.') {
        int cx = x - 3;
        int cy = by + full_h - 1;
        lv_fill_dot(layer, cx, cy, half_t + 4, pal.ion_outer);
        lv_fill_dot(layer, cx, cy, half_t + 2, pal.ion_inner);
        lv_fill_dot(layer, cx, cy, half_t + 1, pal.core);
        return;
    }

    if (ch == '-') {
        int mw = (w * 2) / 3;
        int my = by + top_h;
        int mx = bx + s_mid + 2;
        draw_panaplex_seg_pass(layer, mx, my, mx + mw, my, t, 1, pal);
        draw_panaplex_seg_pass(layer, mx, my, mx + mw, my, t, 2, pal);
        draw_panaplex_seg_pass(layer, mx, my, mx + mw, my, t, 3, pal);
        return;
    }

    uint8_t mask = 0;
    if (ch >= '0' && ch <= '9') mask = PANAPLEX_MAP[ch - '0'];
    else if (ch == 'O' || ch == 'o') mask = 0x3F; // Segmenty A, B, C, D, E, F
    else if (ch == 'L' || ch == 'l') mask = 0x38; // Segmenty D, E, F
    else return;

    struct SegLine { int x1, y1, x2, y2; };
    const SegLine segs[7] = {
        { bx + s_top,     by,          bx + s_top + w, by          }, // A
        { bx + s_top + w, by,          bx + s_mid + w, by + top_h  }, // B
        { bx + s_mid + w, by + top_h,  bx + s_bot + w, by + full_h }, // C
        { bx + s_bot,     by + full_h, bx + s_bot + w, by + full_h }, // D
        { bx + s_mid,     by + top_h,  bx + s_bot,     by + full_h }, // E
        { bx + s_top,     by,          bx + s_mid,     by + top_h  }, // F
        { bx + s_mid,     by + top_h,  bx + s_mid + w, by + top_h  }  // G
    };

    for (int i = 0; i < 7; i++) {
        if (!(mask & (1 << i))) {
            draw_panaplex_seg_pass(layer, segs[i].x1, segs[i].y1, segs[i].x2, segs[i].y2, t, 0, pal);
        }
    }
    for (int pass = 1; pass <= 3; pass++) {
        for (int i = 0; i < 7; i++) {
            if (mask & (1 << i)) {
                draw_panaplex_seg_pass(layer, segs[i].x1, segs[i].y1, segs[i].x2, segs[i].y2, t, pass, pal);
            }
        }
    }
}

/* =========================================================================
 * 2. SILNIK NIXIE (Z MONOGRAMEM OVERLOAD 'OL' WZOROWANYM NA LAMPIE NL-5448)
 * ========================================================================= */
static void draw_nixie_pass(lv_layer_t *layer, float x, float y, float w, float h, char ch, int r, lv_color_t col) {
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float rx = w * 0.45f;

    switch (ch) {
        case '0': {
            lv_smooth_arc(layer, cx, cy, rx, h * 0.50f, 0.0f, 360.0f, r, col);
            break;
        }
        case '1': {
            float sx = x + w * 0.54f;
            lv_smooth_seg(layer, x + w * 0.26f, y + h * 0.20f, sx, y, r, col);
            lv_smooth_seg(layer, sx, y, sx, y + h, r, col);
            break;
        }
        case '2': {
            float top_rx = w * 0.43f;
            float top_ry = h * 0.26f;
            float top_cy = y + top_ry;
            lv_smooth_arc(layer, cx, top_cy, top_rx, top_ry, 175.0f, 370.0f, r, col);

            float p0_rad = 370.0f * (PI_F / 180.0f);
            float p0x = cx + top_rx * std::cos(p0_rad);
            float p0y = top_cy + top_ry * std::sin(p0_rad);

            float end_x = x + w * 0.07f;
            float end_y = y + h;
            lv_smooth_bezier(layer,
                             p0x, p0y,
                             p0x - w * 0.06f, p0y + h * 0.30f,
                             end_x + w * 0.08f, end_y - h * 0.32f,
                             end_x, end_y,
                             r, col);

            lv_smooth_seg(layer, end_x, end_y, x + w * 0.93f, end_y, r, col);
            break;
        }
        case '3': {
            float bot_r = h * 0.27f;
            float bot_cy = y + h - bot_r;
            float bot_rx = w * 0.44f;
            float join_x = cx - w * 0.03f;
            float join_y = bot_cy - bot_r;
            lv_smooth_seg(layer, x + w * 0.12f, y, x + w * 0.88f, y, r, col);
            lv_smooth_seg(layer, x + w * 0.88f, y, join_x, join_y, r, col);
            lv_smooth_arc(layer, join_x, bot_cy, bot_rx, bot_r, -90.0f, 155.0f, r, col);
            break;
        }
        case '4': {
            float vx = x + w * 0.72f;
            float hy = y + h * 0.66f;
            lv_smooth_seg(layer, vx, y + h, vx, y, r, col);
            lv_smooth_seg(layer, vx, y, x + w * 0.07f, hy, r, col);
            lv_smooth_seg(layer, x + w * 0.07f, hy, x + w * 0.93f, hy, r, col);
            break;
        }
        case '5': {
            float lx = x + w * 0.13f;
            float bot_ry = h * 0.30f;
            float bot_cy = y + h - bot_ry;
            float bot_rx = w * 0.44f;
            float arc_cx = cx + w * 0.02f;

            float start_rad = -155.0f * (PI_F / 180.0f);
            float sx = arc_cx + bot_rx * std::cos(start_rad);
            float sy = bot_cy + bot_ry * std::sin(start_rad);

            lv_smooth_seg(layer, x + w * 0.87f, y, lx, y, r, col);
            lv_smooth_seg(layer, lx, y, sx, sy, r, col);
            lv_smooth_arc(layer, arc_cx, bot_cy, bot_rx, bot_ry, -155.0f, 145.0f, r, col);
            break;
        }
        case '6': {
            float bot_r = h * 0.27f;
            float bot_cy = y + h - bot_r;
            float bot_rx = w * 0.44f;
            lv_smooth_arc(layer, cx, bot_cy, bot_rx, bot_r, -172.0f, 180.0f, r, col);

            float lx = cx - bot_rx;
            lv_smooth_bezier(layer,
                             lx, bot_cy,
                             lx, y + h * 0.24f,
                             x + w * 0.32f, y + h * 0.02f,
                             x + w * 0.72f, y,
                             r, col);
            break;
        }
        case '7': {
            lv_smooth_seg(layer, x + w * 0.08f, y, x + w * 0.92f, y, r, col);
            lv_smooth_seg(layer, x + w * 0.92f, y, x + w * 0.34f, y + h, r, col);
            break;
        }
        case '8': {
            float top_r = h * 0.23f;
            float bot_r = h * 0.27f;
            lv_smooth_arc(layer, cx, y + top_r,     w * 0.38f, top_r, 0.0f, 360.0f, r, col);
            lv_smooth_arc(layer, cx, y + h - bot_r, w * 0.44f, bot_r, 0.0f, 360.0f, r, col);
            break;
        }
        case '9': {
            float top_r = h * 0.27f;
            float top_cy = y + top_r;
            float top_rx = w * 0.44f;
            lv_smooth_arc(layer, cx, top_cy, top_rx, top_r, 8.0f, 360.0f, r, col);

            float rx_edge = cx + top_rx;
            lv_smooth_bezier(layer,
                             rx_edge, top_cy,
                             rx_edge, y + h * 0.76f,
                             x + w * 0.68f, y + h * 0.98f,
                             x + w * 0.28f, y + h,
                             r, col);
            break;
        }
        case 'Q': {
            // Monogram Overload 'OL' z lampy NL-5448:
            // Pionowa kreska 'L' przesunięta o 0.12f w prawo od osi owalu 'O',
            // a pozioma stopa wydłużona o 20% (do 0.43f)
            float oval_ry = h * 0.40f;
            float oval_cy = y + oval_ry;
            float lx = cx + w * 0.12f;
            lv_smooth_arc(layer, cx, oval_cy, rx, oval_ry, 0.0f, 360.0f, r, col);
            lv_smooth_seg(layer, lx, oval_cy, lx, y + h, r, col);
            lv_smooth_seg(layer, lx, y + h, lx + w * 0.43f, y + h, r, col);
            break;
        }
    }
}

static void draw_nixie_char(lv_layer_t *layer, int x, int y, char ch, const RetroFontMeta &m, const RetroPalette &pal) {
    int t = m.stroke;
    int half_t = t / 2;

    if (ch == '.') {
        int cx = x - 3;
        int cy = y + m.digit_h - half_t - 1;
        lv_fill_dot(layer, cx, cy, half_t + 4, pal.ion_outer);
        lv_fill_dot(layer, cx, cy, half_t + 2, pal.ion_inner);
        lv_fill_dot(layer, cx, cy, half_t + 1, pal.core);
        return;
    }
    if (ch == '-' || ch == '+') {
        int my = y + m.digit_h / 2;
        int arm = (m.digit_w * 3) / 5;
        int x1 = x + 2;
        int x2 = x1 + arm;
        int mx = (x1 + x2) / 2;
        int half_arm = arm / 2;

        lv_smooth_seg(layer, float(x1), float(my), float(x2), float(my), half_t + 3, pal.ion_outer);
        if (ch == '+') {
            lv_smooth_seg(layer, float(mx), float(my - half_arm), float(mx), float(my + half_arm), half_t + 3, pal.ion_outer);
        }
        lv_smooth_seg(layer, float(x1), float(my), float(x2), float(my), half_t + 1, pal.ion_inner);
        if (ch == '+') {
            lv_smooth_seg(layer, float(mx), float(my - half_arm), float(mx), float(my + half_arm), half_t + 1, pal.ion_inner);
        }
        lv_smooth_seg(layer, float(x1), float(my), float(x2), float(my), half_t, pal.core);
        if (ch == '+') {
            lv_smooth_seg(layer, float(mx), float(my - half_arm), float(mx), float(my + half_arm), half_t, pal.core);
        }
        return;
    }
    if (ch == '~') {
        int my = y + m.digit_h / 2;
        int arm = (m.digit_w * 3) / 5;
        int x1 = x + 2;
        float amp = float(arm) * 0.28f;

        auto draw_wave = [&](int rad, lv_color_t col) {
            constexpr int steps = 28;
            for (int s = 0; s <= steps; ++s) {
                float u = float(s) / float(steps);
                float px = float(x1) + u * float(arm);
                float py = float(my) - amp * std::sin(u * 2.0f * PI_F);
                lv_fill_dot(layer, int(std::lround(px)), int(std::lround(py)), rad, col);
            }
        };

        draw_wave(half_t + 3, pal.ion_outer);
        draw_wave(half_t + 1, pal.ion_inner);
        draw_wave(half_t,     pal.core);
        return;
    }
    if ((ch < '0' || ch > '9') && ch != 'Q') return;

    float fx = float(x + half_t + 2);
    float fy = float(y + half_t);
    float fw = float(m.digit_w - t - 4);
    float fh = float(m.digit_h - t);

    draw_nixie_pass(layer, fx, fy, fw, fh, ch, half_t + 3, pal.ion_outer);
    draw_nixie_pass(layer, fx, fy, fw, fh, ch, half_t + 1, pal.ion_inner);
    draw_nixie_pass(layer, fx, fy, fw, fh, ch, half_t,     pal.core);
}

/* =========================================================================
 * 3. WIRTUALNE CZCIONKI LVGL 9.6.0
 * ========================================================================= */
static constexpr RetroFontMeta META_PANA_80{RetroStyle::Panaplex, 34, 68, 3, 50, 7};
static constexpr RetroFontMeta META_PANA_56{RetroStyle::Panaplex, 26, 52, 3, 40, 5};
static constexpr RetroFontMeta META_NIXIE_80{RetroStyle::Nixie,   41, 68, 3, 49, 0};
static constexpr RetroFontMeta META_NIXIE_56{RetroStyle::Nixie,   31, 52, 3, 38, 0};

static int char_advance(const RetroFontMeta *meta, uint32_t letter) {
    if (letter == '.') return 12;
    if (letter == '-' || letter == '+' || letter == '~') return ((meta->digit_w * 3) / 5) + 10;
    return meta->advance;
}

static bool retro_get_glyph_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *dsc_out, uint32_t letter, uint32_t) {
    const auto *meta = static_cast<const RetroFontMeta *>(font->user_data);
    int adv = char_advance(meta, letter);

    dsc_out->adv_w = adv;
    dsc_out->box_w = 0;
    dsc_out->box_h = 0;
    dsc_out->ofs_x = 0;
    dsc_out->ofs_y = 0;
    dsc_out->format = LV_FONT_GLYPH_FORMAT_A1;
    dsc_out->is_placeholder = false;
    return true;
}

static const void *retro_get_glyph_bitmap(lv_font_glyph_dsc_t *, lv_draw_buf_t *draw_buf) {
    static uint8_t zero_byte = 0;
    if (draw_buf) {
        draw_buf->data = &zero_byte;
        return draw_buf;
    }
    return &zero_byte;
}

static void retro_draw_event_cb(lv_event_t *e) {
    lv_obj_t *label = lv_event_get_target_obj(e);
    const lv_font_t *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    if (!is_retro_font(font)) return;

    lv_layer_t *layer = lv_event_get_layer(e);
    const auto *meta = static_cast<const RetroFontMeta *>(font->user_data);
    const char *text = lv_label_get_text(label);
    const RetroPalette pal = resolve_palette(label);

    lv_area_t coords;
    lv_obj_get_coords(label, &coords);
    int pad_left = lv_obj_get_style_pad_left(label, LV_PART_MAIN);
    int analog_shift = (meta->style == RetroStyle::Nixie && meta->digit_w == 31) ? 10 : 0;

    int cx = coords.x1 + pad_left + 2 + analog_shift;
    int cy = coords.y1 + 2;

    const char *first = text;
    while (*first == ' ') ++first;

    // Stan Overload ("OL"): wyśrodkowany na całej szerokości obszaru odczytu (coords.x1 .. coords.x2)
    if (std::strncmp(first, "OL", 2) == 0) {
        int box_w = coords.x2 - coords.x1 + 1;
        if (meta->style == RetroStyle::Nixie) {
            int ox = coords.x1 + (box_w - meta->digit_w) / 2;
            draw_nixie_char(layer, ox, cy, 'Q', *meta, pal);
        } else {
            int total_w = meta->advance + meta->digit_w + meta->slant;
            int ox = coords.x1 + (box_w - total_w) / 2;
            draw_panaplex_char(layer, ox, cy, 'O', *meta, pal);
            draw_panaplex_char(layer, ox + meta->advance, cy, 'L', *meta, pal);
        }
        return;
    }

    int prefix_w = ((meta->digit_w * 3) / 5) + 10;
    bool draw_prefix = (meta->style == RetroStyle::Nixie && g_nixie_prefix_mode > 0 && *first >= '0' && *first <= '9');

    if (draw_prefix && pad_left == 0) {
        cx += prefix_w;
    }

    if (draw_prefix) {
        char sym = (g_nixie_prefix_mode == 2) ? '~' : '+';
        draw_nixie_char(layer, cx - prefix_w, cy, sym, *meta, pal);
    }

    for (const char *p = text; *p; ++p) {
        if (*p == ' ') {
            cx += meta->advance / 2;
            continue;
        }
        if (meta->style == RetroStyle::Panaplex) draw_panaplex_char(layer, cx, cy, *p, *meta, pal);
        else draw_nixie_char(layer, cx, cy, *p, *meta, pal);
        cx += char_advance(meta, uint8_t(*p));
    }
}

static constexpr lv_font_t make_retro_font(int32_t line_h, int32_t base_l, const RetroFontMeta *meta) {
    lv_font_t f{};
    f.get_glyph_dsc = retro_get_glyph_dsc;
    f.get_glyph_bitmap = retro_get_glyph_bitmap;
    f.line_height = line_h;
    f.base_line = base_l;
    f.subpx = LV_FONT_SUBPX_NONE;
    f.user_data = const_cast<RetroFontMeta *>(meta);
    return f;
}

} // namespace

const lv_font_t openosc_panaplex_80 = make_retro_font(74, 4, &META_PANA_80);
const lv_font_t openosc_panaplex_56 = make_retro_font(58, 2, &META_PANA_56);
const lv_font_t openosc_nixie_80    = make_retro_font(74, 4, &META_NIXIE_80);
const lv_font_t openosc_nixie_56    = make_retro_font(58, 2, &META_NIXIE_56);

bool is_retro_font(const lv_font_t *font) {
    return font == &openosc_panaplex_80 || font == &openosc_panaplex_56 ||
           font == &openosc_nixie_80    || font == &openosc_nixie_56;
}

void attach_retro_renderer(lv_obj_t *label) {
    const uint32_t count = lv_obj_get_event_count(label);
    for (uint32_t i = 0; i < count; ++i) {
        lv_event_dsc_t *dsc = lv_obj_get_event_dsc(label, i);
        if (lv_event_dsc_get_cb(dsc) == retro_draw_event_cb) return;
    }
    lv_obj_add_event_cb(label, retro_draw_event_cb, LV_EVENT_DRAW_MAIN, nullptr);
}

void set_nixie_prefix_mode(int mode) {
    g_nixie_prefix_mode = mode;
}

bool is_nixie_prefix_active() {
    return g_nixie_prefix_mode > 0;
}

void set_retro_compact(bool compact) {
    g_retro_compact = compact;
}

bool is_retro_compact() {
    return g_retro_compact;
}

} // namespace openosc::ui
