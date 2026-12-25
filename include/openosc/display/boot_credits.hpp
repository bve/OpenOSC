#pragma once
#include <cstdint>

namespace openosc::boot_splash {
struct CreditGlyph {
    uint16_t bitmap;
    uint8_t advance;
    int8_t x, y;
    uint8_t width, height;
};
struct CreditGroup {
    const uint16_t *offsets;
    const uint16_t *names;
    uint16_t origin;
    uint8_t count;
};
constexpr uint32_t scramble(uint32_t word) {
    word ^= word << 13;
    word ^= word >> 17;
    return word ^ (word << 5);
}

inline uint16_t blendCredit(uint16_t background, unsigned alpha, unsigned ink) {
    unsigned result = 0;
    constexpr unsigned shifts[] = {11, 5, 0};
    for (unsigned shift : shifts) {
        const unsigned mask = shift == 5 ? 63 : 31;
        const unsigned a = (background >> shift) & mask, b = (ink >> shift) & mask;
        result |= ((a * (3 - alpha) + b * alpha + 1) / 3) << shift;
    }
    return uint16_t(result);
}

template<unsigned Slots>
void drawCredits(const CreditGroup &group, uint16_t *frame, uint32_t &seed,
                 unsigned columns, unsigned columnWidth, unsigned rowStride,
                 const CreditGlyph *glyphs, const uint8_t *masks,
                 unsigned width, unsigned baseline, unsigned inset, unsigned pitch, unsigned ink) {
    uint8_t order[Slots];
    for (unsigned i = 0; i < group.count; ++i) order[i] = i;
    for (unsigned slot = 0; slot < group.count; ++slot) {
        // Pick one of the remaining names (Fisher–Yates).
        const unsigned remaining = group.count - slot;
        seed = scramble(seed);
        const unsigned pick = (uint64_t(seed) * remaining) >> 32;
        const unsigned name = order[pick];
        order[pick] = order[remaining - 1];
        auto *cell = frame + group.origin + (slot / columns) * rowStride + (slot % columns) * columnWidth;
        const auto *text = group.names + group.offsets[name];
        unsigned left = inset * 4; // The generator lays out glyph advances in quarter-pixels.
        while (*text != 65535) {
            const auto &g = glyphs[*text++];
            const int gx = int((left + 2) / 4) + g.x, gy = int(baseline) + g.y;
            for (unsigned i = 0; i < unsigned(g.width) * g.height; ++i) {
                unsigned alpha = (masks[g.bitmap + i / 4] >> (2 * (i % 4))) & 3;
                const int x = gx + int(i % g.width);
                const int y = gy + int(i / g.width);
                if (alpha && x >= 1 && x < int(columnWidth) - 1 && y >= 0 && y < int(pitch)) {
                    auto &pixel = cell[y * width + x];
                    pixel = blendCredit(pixel, alpha, ink);
                }
            }
            left += g.advance;
        }
    }
}
} // namespace openosc::boot_splash
