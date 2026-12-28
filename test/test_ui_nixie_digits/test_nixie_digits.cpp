// The Nixie reading face (GitHub #351): bitmap digits in the Segment face's metrics, with a glyph of the
// tube's ten unlit cathodes that NixieDigits draws behind every lit digit.
#include "openosc/ui/components/nixie_digits.hpp"
#include "openosc/ui/components/tube_digits.hpp"
#include "openosc/ui/fonts.hpp"
#include <initializer_list>
#include <string>
#include <unity.h>
#include <vector>

using openosc::ui::NixieDigits;

namespace {
struct Face { const char *name; const lv_font_t *font, *segment; };
const Face faces[] = {{"nixie 80", &openosc_nixie_80, &openosc_segment_80}, {"nixie 72", &openosc_nixie_72, &openosc_segment_72},
                      {"nixie 64", &openosc_nixie_64, &openosc_segment_64}, {"nixie 52", &openosc_nixie_52, &openosc_segment_52}};
constexpr uint32_t Minus = 0x2212;
// A glyph on its advance cell: x from the cell's left, `up` in rows above the base line.
struct Glyph {
    lv_font_glyph_dsc_t dsc{};
    std::vector<uint8_t> pixels; // box_w x box_h, no padding.
    uint8_t at(int x, int up) const {
        const int column = x - dsc.ofs_x, row = dsc.ofs_y + dsc.box_h - 1 - up;
        return column < 0 || column >= dsc.box_w || row < 0 || row >= dsc.box_h ? 0 : pixels[size_t(row * dsc.box_w + column)];
    }
};
Glyph draw(const Face &face, uint32_t letter) {
    Glyph glyph;
    TEST_ASSERT_TRUE_MESSAGE(lv_font_get_glyph_dsc(face.font, &glyph.dsc, letter, 0), face.name);
    if (!glyph.dsc.box_w || !glyph.dsc.box_h) return glyph;
    auto *buffer = lv_draw_buf_create(glyph.dsc.box_w, glyph.dsc.box_h, LV_COLOR_FORMAT_A8, 0);
    TEST_ASSERT_NOT_NULL(buffer);
    TEST_ASSERT_NOT_NULL(lv_font_get_glyph_bitmap(&glyph.dsc, buffer));
    for (int y = 0; y < glyph.dsc.box_h; ++y)
        glyph.pixels.insert(glyph.pixels.end(), buffer->data + y * int(buffer->header.stride), buffer->data + y * int(buffer->header.stride) + glyph.dsc.box_w);
    lv_draw_buf_destroy(buffer);
    return glyph;
}
int width(const lv_font_t *font, uint32_t letter) { return lv_font_get_glyph_width(font, letter, 0); }
int width(const Face &face, const char *text) {
    int sum = 0;
    for (const char *p = text; *p; ++p) sum += width(face.font, uint32_t(*p));
    return sum;
}
const char digits[] = "0123456789";
} // namespace

void setUp() {}
void tearDown() {}

void test_only_the_four_sizes_are_the_face() {
    for (const auto &face : faces) {
        TEST_ASSERT_TRUE_MESSAGE(NixieDigits::has(face.font), face.name);
        TEST_ASSERT_FALSE_MESSAGE(NixieDigits::has(face.segment), face.name);
    }
    TEST_ASSERT_FALSE(NixieDigits::has(&openosc::ui::TubeDigits::PanaplexLarge));
    TEST_ASSERT_FALSE(NixieDigits::has(&openosc_numeric_40)); // A fallback size.
}

// The Segment face's line and advances at each size: MeterReading lays both out alike.
void test_metrics_are_the_segment_faces() {
    for (const auto &face : faces) {
        TEST_ASSERT_EQUAL_INT_MESSAGE(face.segment->line_height, face.font->line_height, face.name);
        TEST_ASSERT_EQUAL_INT_MESSAGE(face.segment->base_line, face.font->base_line, face.name);
        for (uint32_t letter : {uint32_t('0'), uint32_t('8'), uint32_t('.'), uint32_t(','), uint32_t('-'), Minus})
            TEST_ASSERT_EQUAL_INT_MESSAGE(width(face.segment, letter), width(face.font, letter), face.name);
    }
}

// A digit change moves nothing, and an indicator's mark takes the minus's place.
void test_columns_are_fixed() {
    for (const auto &face : faces) {
        for (const char *c = digits; *c; ++c) TEST_ASSERT_EQUAL_INT_MESSAGE(width(face.font, '0'), width(face.font, uint32_t(*c)), face.name);
        for (uint32_t mark : {uint32_t('+'), uint32_t('~'), Minus}) TEST_ASSERT_EQUAL_INT_MESSAGE(width(face.font, '-'), width(face.font, mark), face.name);
        TEST_ASSERT_EQUAL_INT_MESSAGE(width(face.font, '0'), width(face.font, NixieDigits::Cathodes), face.name);
        lv_font_glyph_dsc_t glyph;
        for (uint32_t other : {uint32_t('A'), uint32_t('E'), uint32_t(0x416), uint32_t(0x7f)})
            TEST_ASSERT_FALSE_MESSAGE(lv_font_get_glyph_dsc(face.font, &glyph, other, 0), face.name); // Another face draws the text.
    }
}

// The reading label is as large as its text and clips the rest: no glyph, glow included, leaves its
// advance cell or the line.
void test_glyphs_stay_in_their_cells() {
    for (const auto &face : faces)
        for (uint32_t letter : {uint32_t('0'), uint32_t('1'), uint32_t('2'), uint32_t('3'), uint32_t('4'), uint32_t('5'), uint32_t('6'),
                                uint32_t('7'), uint32_t('8'), uint32_t('9'), uint32_t('+'), uint32_t('-'), uint32_t('~'), uint32_t('.'),
                                uint32_t(','), uint32_t('O'), uint32_t('L'), Minus, NixieDigits::Cathodes}) {
            const auto glyph = draw(face, letter);
            const std::string where = std::string(face.name) + " U+" + std::to_string(letter);
            TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, glyph.dsc.box_w, where.c_str());
            TEST_ASSERT_GREATER_OR_EQUAL_INT_MESSAGE(0, glyph.dsc.ofs_x, where.c_str());
            TEST_ASSERT_LESS_OR_EQUAL_INT_MESSAGE(glyph.dsc.adv_w, glyph.dsc.ofs_x + glyph.dsc.box_w, where.c_str());
            TEST_ASSERT_GREATER_OR_EQUAL_INT_MESSAGE(-face.font->base_line, glyph.dsc.ofs_y, where.c_str());
            TEST_ASSERT_LESS_OR_EQUAL_INT_MESSAGE(face.font->line_height - face.font->base_line, glyph.dsc.ofs_y + glyph.dsc.box_h, where.c_str());
        }
}

// The DMM's reading box is 296 px. Beside the digits, the smallest size leaves room for the widest unit.
void test_five_digits_fit_the_reading_box() {
    TEST_ASSERT_LESS_OR_EQUAL_INT(296, width(faces[0], "-12.345"));
    TEST_ASSERT_LESS_OR_EQUAL_INT(250, width(faces[3], "-12.345"));
}

// The stack holds every numeral's wire, without a glow: each lit numeral covers a part of it only.
void test_the_cathode_stack_holds_every_numeral() {
    for (const auto &face : faces) {
        const auto stack = draw(face, NixieDigits::Cathodes);
        const int cell = stack.dsc.adv_w, top = face.font->line_height - face.font->base_line;
        unsigned wires = 0;
        for (int up = -int(face.font->base_line); up < top; ++up)
            for (int x = 0; x < cell; ++x) wires += stack.at(x, up) == 255;
        std::vector<std::vector<uint8_t>> seen;
        for (const char *c = digits; *c; ++c) {
            const auto glyph = draw(face, uint32_t(*c));
            const std::string where = std::string(face.name) + " " + *c;
            unsigned lit = 0, glow = 0;
            for (int up = -int(face.font->base_line); up < top; ++up)
                for (int x = 0; x < cell; ++x) {
                    const auto alpha = glyph.at(x, up);
                    if (alpha == 255) { ++lit; TEST_ASSERT_NOT_EQUAL_UINT8_MESSAGE(0, stack.at(x, up), where.c_str()); }
                    glow += alpha && alpha < 255 && !stack.at(x, up);
                }
            TEST_ASSERT_GREATER_THAN_UINT_MESSAGE(50, lit, where.c_str());
            TEST_ASSERT_LESS_THAN_UINT_MESSAGE(wires, lit, where.c_str()); // The other cathodes stay unlit.
            TEST_ASSERT_GREATER_THAN_UINT_MESSAGE(50, glow, where.c_str()); // A lit wire glows past the stack's wires.
            for (const auto &other : seen) TEST_ASSERT_TRUE_MESSAGE(other != glyph.pixels, where.c_str());
            seen.push_back(glyph.pixels);
        }
    }
}

int main() {
    lv_init();
    UNITY_BEGIN();
    RUN_TEST(test_only_the_four_sizes_are_the_face);
    RUN_TEST(test_metrics_are_the_segment_faces);
    RUN_TEST(test_columns_are_fixed);
    RUN_TEST(test_glyphs_stay_in_their_cells);
    RUN_TEST(test_five_digits_fit_the_reading_box);
    RUN_TEST(test_the_cathode_stack_holds_every_numeral);
    return UNITY_END();
}
