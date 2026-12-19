#include "openosc/ui/components/generator_preview.hpp"
#include "openosc/ui/text_direction.hpp"
#include "openosc/ui/components/text_fit.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/ui/components/elements.hpp"
#include "openosc/generator/capabilities.hpp"
#include <cmath>
#include <cstring>

namespace openosc::ui {
lv_obj_t *GeneratorPreview::create(lv_obj_t *parent) {
    valid_ = false;
    object_ = lv_obj_create(parent);
    lv_obj_remove_style_all(object_);
    lv_obj_set_scrollable(object_, false);
    lv_obj_add_event_cb(object_, draw, LV_EVENT_DRAW_MAIN, this);
    return object_;
}
// The panel behind the curve (the theme's panel colour) and its grid.
void GeneratorPreview::panel(uint32_t fill, uint32_t grid) {
    if (!object_) return;
    grid_ = grid;
    lv_obj_set_style_radius(object_, 6, 0);
    lv_obj_set_style_bg_opa(object_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(object_, lv_color_hex(fill), 0);
    lv_obj_invalidate(object_);
}
// Local maxima of the cycle that rise 8 % of its span above the valleys around them (the cycle is
// circular: the end continues into the start). One or two: three periods fit the plot; up to six:
// two; more: one, the whole detail.
unsigned GeneratorPreview::periodsOf(const uint16_t *cycle, bool arbitrary) {
    if (!arbitrary) return 3;
    constexpr unsigned N = 96;
    constexpr int Hysteresis = 80;
    unsigned peaks = 0;
    int mode = 0; // 0 direction not known yet, 1 rising, 2 falling.
    int extreme = cycle[0], low = cycle[0];
    for (unsigned i = 1; i < 2 * N; ++i) { // Twice round: only the second round counts.
        const int value = cycle[i % N];
        if (mode == 0) {
            if (value > extreme) extreme = value;
            if (value < low) low = value;
            if (value - low > Hysteresis) { mode = 1; extreme = value; }
            else if (extreme - value > Hysteresis) { mode = 2; extreme = value; }
        } else if (mode == 1) {
            if (value > extreme) extreme = value;
            else if (extreme - value > Hysteresis) { if (i >= N) ++peaks; mode = 2; extreme = value; }
        } else {
            if (value < extreme) extreme = value;
            else if (value - extreme > Hysteresis) { mode = 1; extreme = value; }
        }
    }
    return peaks <= 2 ? 3 : peaks <= 6 ? 2 : 1;
}
// What of the sweep and the burst the picture shows: mode, direction, the ends' ratio, cycles, idle.
uint32_t GeneratorPreview::keyOf(const generator::Settings &s) {
    uint32_t ratio = 0;
    if (s.sweeping()) { const uint64_t r = uint64_t(s.sweepHighHz()) * 4 / s.sweepLowHz(); ratio = r > 255 ? 255 : uint32_t(r); }
    return uint32_t(s.sweep) | uint32_t(s.sweepDirection) << 2 | uint32_t(s.burstCycles) << 4 | uint32_t(s.burstIdle) << 10 | ratio << 16 |
           uint32_t(s.sweep == generator::SweepMode::Linear ? 1 : 0) << 26;
}
void GeneratorPreview::update(const generator::Settings &settings, uint32_t color, const uint16_t *samples, unsigned points, uint32_t revision) {
    char level[sizeof level_];
    generator::LevelText::describe(settings, level, sizeof level);
    const uint32_t shown = settings.arbitrary() && samples ? revision + 1 : 0; // Which waveform it draws (0: a built one).
    if (valid_ && shape_ == settings.shape && duty_ == settings.dutyPermille && color_ == color && revision_ == shown && key_ == keyOf(settings) && !std::strcmp(level, level_))
        return;
    std::memcpy(level_, level, sizeof level_);
    revision_ = shown;
    if (settings.arbitrary()) { // The loaded codes, one in points/96 (their full 0..4095 span on the 0..1000 grid).
        valid_ = samples && generator::ArbitraryLimits::points(points);
        for (unsigned i = 0; valid_ && i < 96; ++i) { // Of the points in each 1/96, the one furthest from the previous drawn: a narrow spike survives.
            const unsigned first = i * points / 96, last = (i + 1) * points / 96 > first ? (i + 1) * points / 96 : first + 1;
            const int before = i ? samples_[i - 1] : int(uint32_t(samples[0]) * 1000 / generator::ArbitraryLimits::MaximumCode);
            int chosen = before, distance = -1;
            for (unsigned k = first; k < last && k < points; ++k) {
                const int value = int(uint32_t(samples[k]) * 1000 / generator::ArbitraryLimits::MaximumCode);
                const int away = value > before ? value - before : before - value;
                if (away > distance || (k == first && distance < 0)) { distance = away; chosen = value; }
            }
            samples_[i] = uint16_t(chosen);
        }
        cycle_ = 96;
    } else {
        auto preview = settings;
        preview.level=generator::Level::Custom;
        preview.minimumCode = 0;
        preview.maximumCode = 1000;
        preview.sweep = generator::SweepMode::Off;
        preview.burstCycles = 0;
        valid_ = generator::WaveTable::build(preview, samples_, 96);
        cycle_ = 96;
        if (valid_ && settings.bursting()) { // The whole burst: its cycles, then the idle ones.
            const unsigned all = unsigned(settings.burstCycles) + settings.burstIdle, per = all ? Capacity / all : 0;
            preview.burstCycles = settings.burstCycles; preview.burstIdle = settings.burstIdle;
            valid_ = per >= 4 && generator::WaveTable::build(preview, samples_, per * all);
            cycle_ = uint16_t(per * all);
        } else if (valid_ && settings.sweeping()) { // A chirp of the shape: its cycles get quicker (or slower) along the plot.
            uint16_t one[96];
            for (unsigned i = 0; i < 96; ++i) one[i] = samples_[i];
            const double ratio = double(settings.sweepHighHz()) / settings.sweepLowHz(), shown = ratio < 8 ? (ratio < 1.5 ? 1.5 : ratio) : 8;
            const bool log = settings.sweep == generator::SweepMode::Log;
            double phase = 0;
            for (unsigned i = 0; i < Capacity; ++i) {
                double position = double(i) / (Capacity - 1);
                if (settings.sweepDirection == generator::SweepDirection::Down) position = 1 - position;
                else if (settings.sweepDirection == generator::SweepDirection::UpDown) position = position < .5 ? position * 2 : 2 - position * 2;
                const double rate = 1.5 * (log ? std::pow(shown, position) : 1 + (shown - 1) * position); // Cycles across the plot.
                phase += rate / Capacity;
                samples_[i] = one[unsigned((phase - std::floor(phase)) * 96) % 96];
            }
            cycle_ = Capacity;
        }
    }
    if (valid_ && !settings.arbitrary() && generator::Capabilities::Levels) {
        // The curve on the whole DAC range (0..4095 over the plot): a small amplitude draws small.
        const auto codes = generator::Levels::codes(settings);
        const unsigned low = unsigned(codes.minimum) * 1000 / 4095, high = unsigned(codes.maximum) * 1000 / 4095;
        const unsigned count = cycle_ == Capacity || settings.bursting() ? cycle_ : 96;
        for (unsigned i = 0; i < count && i < Capacity; ++i) samples_[i] = uint16_t(low + unsigned(samples_[i]) * (high - low) / 1000);
    }
    key_ = keyOf(settings);
    periods_ = uint8_t(!valid_ || settings.bursting() || settings.sweeping() ? 1 : periodsOf(samples_, settings.arbitrary()));
    shape_ = settings.shape;
    duty_ = settings.dutyPermille;
    color_ = color;
    lv_obj_invalidate(object_);
}
void GeneratorPreview::draw(lv_event_t *event) {
    auto &self = *static_cast<GeneratorPreview *>(lv_event_get_user_data(event));
    if (!self.valid_) return;
    lv_area_t area;
    lv_obj_get_coords(self.object_, &area);
    const int width = lv_area_get_width(&area), height = lv_area_get_height(&area);
    if (height < 24 || width < 2) return;
    lv_draw_label_dsc_t label;
    ui::TextDirection::init(label);
    label.font = Elements::font(12);
    label.color = lv_color_hex(0x94a3b8);
    lv_area_t caption = {area.x1 + 6, area.y2 - 15, area.x2 - 6, area.y2 - 2};
    const unsigned periods = self.periods_ ? self.periods_ : 1;
    if (height >= 50 && periods > 1) { // The tag: how many periods the plot shows.
        // LVGL draws after this callback returns: the text must outlive it (a stack buffer showed as garbage).
        i18n::format<TextId::GeneratorPeriods>(self.tag_, sizeof self.tag_, i18n::Integer(long(periods)));
        label.text = self.tag_;
        label.align = LV_TEXT_ALIGN_RIGHT;
        TextDiagnostics::drawn("GeneratorPreview", label.text, label.font, width / 2);
        lv_draw_label(lv_event_get_layer(event), &label, &caption);
    }
    const int top = area.y1 + (height < 50 ? 2 : 8);
    const int span = height < 50 ? height - 4 : height - 16;
    const int xRange = width - 1;
    lv_draw_line_dsc_t faint;
    lv_draw_line_dsc_init(&faint);
    faint.color = lv_color_hex(self.grid_); // A little above the panel: the grid and the period marks.
    faint.width = 1;
    if (height >= 50) {
        lv_point_precise_t line[2];
        faint.points = line;
        faint.point_cnt = 2;
        for (int quarter = 1; quarter <= 3; ++quarter) { // The grid: quarters of the DAC range.
            line[0] = {lv_value_precise_t(area.x1 + 4), lv_value_precise_t(top + span * quarter / 4)};
            line[1] = {lv_value_precise_t(area.x2 - 4), lv_value_precise_t(top + span * quarter / 4)};
            lv_draw_line(lv_event_get_layer(event), &faint);
        }
    }
    if (height >= 50 && periods > 1) {
        lv_point_precise_t line[2];
        faint.points = line;
        faint.point_cnt = 2;
        for (unsigned p = 1; p < periods; ++p) {
            const lv_value_precise_t x = lv_value_precise_t(area.x1 + int(p) * xRange / int(periods));
            line[0] = {x, lv_value_precise_t(top)};
            line[1] = {x, lv_value_precise_t(top + span)};
            lv_draw_line(lv_event_get_layer(event), &faint);
        }
    }
    // One polyline a period, 97 points each (the last is the next period's first), so a table whose end
    // does not meet its start shows the jump.
    const unsigned cycle = self.cycle_ ? self.cycle_ : 96;
    lv_point_precise_t points[97]; // A long cycle (a burst, a sweep) goes in pieces of 96 segments.
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(self.color_);
    line.width = 1;
    line.points = points;
    for (unsigned p = 0; p < periods; ++p) {
        for (unsigned from = 0; from < cycle; from += 96) {
            const unsigned n = cycle - from < 96 ? cycle - from : 96;
            for (unsigned i = 0; i <= n; ++i) {
                const unsigned at = from + i;
                points[i] = {lv_value_precise_t(area.x1 + int((p * cycle + at) * xRange / (cycle * periods))),
                             lv_value_precise_t(top + (1000 - self.samples_[at % cycle]) * span / 1000)};
            }
            line.point_cnt = n + 1;
            lv_draw_line(lv_event_get_layer(event), &line);
        }
    }
}
} // namespace openosc::ui
