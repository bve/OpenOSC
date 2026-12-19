#pragma once
#include "lvgl.h"
#include "openosc/generator/waveform.hpp"

namespace openosc::ui {
class GeneratorPreview {
public:
    lv_obj_t *create(lv_obj_t *parent);
    void panel(uint32_t fill, uint32_t grid);
    // An Arbitrary setting draws `samples` (its `points` codes, `revision` the loaded one's); none: no curve.
    void update(const generator::Settings &settings, uint32_t color, const uint16_t *samples = nullptr, unsigned points = 0, uint32_t revision = 0);

private:
    static void draw(lv_event_t *event);
    // Periods of the 96-sample cycle the plot shows: 3 for a built waveform; an Arbitrary one shows
    // fewer the more it wiggles, so a detailed table (an ECG) stays readable.
    static unsigned periodsOf(const uint16_t *cycle, bool arbitrary);
    static uint32_t keyOf(const generator::Settings &settings);
    lv_obj_t *object_ = nullptr;
    static constexpr unsigned Capacity = 288;
    uint16_t samples_[Capacity]{}; // One period (or the whole burst or sweep) on a 0..1000 grid.
    uint16_t cycle_ = 96;          // Its samples.
    uint8_t periods_ = 1;
    char tag_[40] = ""; // The "Periods xN" text, kept for the draw LVGL does later.
    uint32_t key_ = 0;             // The sweep and burst settings it was built from.
    char level_[64] = ""; // generator::LevelText::describe(): the footer line (UTF-8: Cyrillic takes two bytes a letter).
    generator::Shape shape_ = generator::Shape::Sine;
    uint16_t duty_ = 0;
    uint32_t revision_ = 0;
    uint32_t color_ = 0, grid_ = 0x2a4258;
    bool valid_ = false;
};
} // namespace openosc::ui
