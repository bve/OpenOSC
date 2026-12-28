#include "openosc/ui/components/tube_digits.hpp"
#include "openosc/ui/components/stroke_raster.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace openosc::ui {
namespace {
// A segment's centre line on the outline box: x0 y0 x1 y1 in percent of the box.
struct Stroke { int16_t v[4]; };
// Segments A to G. The middle bar stands above the centre.
constexpr int Middle = 45;
constexpr Stroke segments[] = {
    {{0, 0, 100, 0}}, {{100, 0, 100, Middle}}, {{100, Middle, 100, 100}}, {{0, 100, 100, 100}},
    {{0, Middle, 0, 100}}, {{0, 0, 0, Middle}}, {{0, Middle, 100, Middle}}};
constexpr uint8_t litSegments[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f}; // 0..9
constexpr uint8_t LitO = 0x3f, LitL = 0x38, LitMinus = 0x40;

// One size of the face. The outline box holds the strokes' centre lines: its top is the first row, its
// left the glyph's `left`; the top edge is `slant` pixels right of the bottom one.
struct Size {
    float radius;        // Half the stroke.
    uint8_t width, height, slant, advance, left;
    uint8_t arm, signAdvance, signLeft; // The sign's box width and place.
    uint8_t point;       // The decimal point's centre in its PointAdvance.
};
constexpr int PointAdvance = 12, Margin = 6, PointMargin = Margin + 1; // Room for the glow around the strokes.
constexpr float PointGrowth = 1; // The point's radius over the stroke's.
constexpr int CoreRows = 2;      // Of a stroke below its centre line, for either stroke width.
constexpr int GlowRows = 3;      // A line's rows above and below the digits.
constexpr Size PanaplexLargeSize{2.5f, 38, 63, 7, 51, 3, 18, 27, 1, 3}, PanaplexSmallSize{2, 31, 48, 5, 42, 2, 14, 22, 1, 3};
constexpr uint32_t MinusSign = 0x2212;
bool drawn(uint32_t letter) {
    if (letter < 0x20 || letter > 0x7e) return false;
    const char c = char(letter);
    return c == '.' || c == ' ' || c == '-' || c == 'O' || c == 'L' || (c >= '0' && c <= '9');
}
const Size &sizeOf(const lv_font_t *font) { return *static_cast<const Size *>(font->dsc); }
bool describe(const lv_font_t *font, lv_font_glyph_dsc_t *glyph, uint32_t letter, uint32_t) {
    const auto &size = sizeOf(font);
    if (letter == MinusSign) letter = '-';
    if (!drawn(letter)) return false;
    const char c = char(letter);
    glyph->gid.index = letter;
    glyph->format = LV_FONT_GLYPH_FORMAT_A8;
    if (c == ' ') { glyph->adv_w = size.advance / 2; return true; } // No box: nothing is drawn.
    glyph->box_h = uint16_t(size.height + 2 * Margin + 1);
    glyph->ofs_y = CoreRows - Margin;
    if (c == '.') {
        glyph->adv_w = PointAdvance; glyph->box_w = 2 * PointMargin + 1; glyph->ofs_x = int16_t(size.point - PointMargin);
        return true;
    }
    const bool narrow = c == '-';
    glyph->adv_w = narrow ? size.signAdvance : size.advance;
    glyph->box_w = uint16_t((narrow ? size.arm : size.width) + size.slant + 2 * Margin + 1);
    glyph->ofs_x = int16_t((narrow ? size.signLeft : size.left) - Margin);
    return true;
}
class Outline {
public:
    Outline(const Size &size, StrokeRaster &raster, int width)
        : size_(size), raster_(raster), width_(float(width)), phase_(size.radius == std::floor(size.radius) ? .5f : 0) {}
    void draw(const Stroke &s) const { line(at(s.v[0], s.v[1]), at(s.v[2], s.v[3])); }

private:
    using Point = StrokeRaster::Point;
    Point at(int x, int y) const {
        return {Margin + phase_ + (x * width_ + (100 - y) * float(size_.slant)) / 100, Margin + phase_ + y * float(size_.height) / 100};
    }
    // Upright and level lines on whole pixels keep both edges sharp.
    float whole(float v) const { return std::round(v - phase_) + phase_; }
    void line(Point a, Point b) const {
        if (a.x == b.x) a.x = b.x = whole(a.x);
        if (a.y == b.y) a.y = b.y = whole(a.y);
        raster_.line(a, b);
    }
    const Size &size_;
    StrokeRaster &raster_;
    float width_, phase_; // phase_: an even stroke's centre line runs between two pixels.
};
void drawSegments(const Size &size, StrokeRaster &raster, const Outline &outline, char c) {
    const uint8_t lit = c == '-' ? LitMinus : c == 'O' ? LitO : c == 'L' ? LitL : litSegments[c - '0'];
    const auto draw = [&](unsigned mask) {
        for (unsigned i = 0; i < sizeof segments / sizeof *segments; ++i) if (mask >> i & 1) outline.draw(segments[i]);
    };
    if (c != '-') { raster.unlit(size.radius); draw(~unsigned(lit)); }
    raster.lit(size.radius);
    draw(lit);
}
const void *render(lv_font_glyph_dsc_t *glyph, lv_draw_buf_t *buffer) {
    if (!buffer) return nullptr;
    const auto &size = sizeOf(glyph->resolved_font);
    const char c = char(glyph->gid.index);
    const unsigned stride = buffer->header.stride;
    std::memset(buffer->data, 0, size_t(stride) * glyph->box_h);
    StrokeRaster raster(buffer->data, stride, glyph->box_w, glyph->box_h);
    if (c == '.') { // Its bottom on the digits' bottom.
        const StrokeRaster::Point centre{float(PointMargin), float(Margin + size.height + CoreRows) + .5f - size.radius - PointGrowth};
        raster.lit(size.radius + PointGrowth);
        raster.line(centre, centre);
    } else {
        drawSegments(size, raster, Outline(size, raster, c == '-' ? size.arm : size.width), c);
    }
    lv_draw_buf_flush_cache(buffer, nullptr);
    return buffer;
}
constexpr lv_font_t font(const Size &size) {
    lv_font_t f{};
    f.dsc = &size;
    f.get_glyph_dsc = describe;
    f.get_glyph_bitmap = render;
    f.line_height = size.height + 2 * CoreRows + 1 + 2 * GlowRows;
    f.base_line = GlowRows;
    f.subpx = LV_FONT_SUBPX_NONE;
    f.kerning = LV_FONT_KERNING_NONE;
    return f;
}
} // namespace
constexpr lv_font_t TubeDigits::PanaplexLarge = font(PanaplexLargeSize), TubeDigits::PanaplexSmall = font(PanaplexSmallSize);
} // namespace openosc::ui
