#pragma once
#include "lvgl.h"
#include "openosc/ui/scope/model.hpp"
#include "openosc/ui/scope/channel_view.hpp"
#include "openosc/ui/scope/plot_frame.hpp"
#include "openosc/ui/scope/record_gaps.hpp"
#include "openosc/ui/scope/spectrum_labels.hpp"
#include "openosc/settings/color_value.hpp"

namespace openosc::dmm {
class ReadingTrace;
}
namespace openosc::scope {
struct TrendView;
}
namespace openosc::plot {
// The plot's colours. trigger: FollowSource draws the trigger marks in the source channel's colour;
// tagText: Contrast writes on a coloured tag (zero tags, the active cursor's) in the ink that
// contrasts with that tag (ColorContrast); readout: neutral texts on the plot (scales, record-edge
// and spectrum labels); meter: the DMM trace's line, zero tag and level cursors. The
// Scope appearance's Trigger, TagText, Readout and DMM roles (ScopeLook).
// channels: the on-screen CH1 and CH2 slots' colours; view: the slot each input shows in (channel()).
struct Palette {
    static constexpr uint32_t FollowSource = 0xffffffffu, Contrast = 0xfffffffeu;
    uint32_t background = 0, grid = 0, channels[2]{}, math = 0, reference = 0xa78bfa, cursor = 0xe2e8f0;
    uint32_t trigger = FollowSource, tagText = Contrast, readout = 0xe2e8f0, meter = 0x4ade80;
    ChannelView view;
    // An input's colour on screen; the DMM trace (2) keeps its own in either channel order.
    uint32_t channel(unsigned input) const { return input < 2 ? channels[view.slot(input)] : meter; }
    uint32_t triggerColor(unsigned source) const { return trigger == FollowSource ? channel(source) : trigger; }
    uint32_t tagInk(uint32_t fill) const { return tagText == Contrast ? ColorContrast::ink(fill) : tagText; }
};
// The trigger level marker's limit feedback (issue #61), drawn in the right margin only. limit: the
// level at the upper (+1) or lower (-1) end of its range, a small "!" badge beside the marker while
// it stays there; pulse: a press against that end, the marker drawn taller (TriggerPulse's beats).
struct TriggerMark {
    int8_t limit = 0;
    bool pulse = false;
    bool operator==(const TriggerMark &o) const { return limit == o.limit && pulse == o.pulse; }
    bool operator!=(const TriggerMark &o) const { return !(*this == o); }
};
class Painter {
public:
    // frame: the whole waveform object; the plot is frame less the PlotFrame margins. meter: the
    // readings of the Scope's DMM trace (Options::meter), drawn in Y-T and Y-T+FFT at every timebase.
    // trend: the min/max/mean points of a trend, drawn in place of the channels' traces and the DMM line
    // while it is valid, in the record's own view (trend_drawing.cpp).
    Painter(lv_layer_t *layer, const lv_area_t &frame, Model &model, const Palette &palette,
            bool inlineScales = true, TriggerMark trigger = {}, int counterHeight = 0,
            const dmm::ReadingTrace *meter = nullptr, const scope::TrendView *trend = nullptr)
        : layer_(layer), frame_(frame), area_(plotArea(frame, model.options())), model_(model), palette_(palette), inlineScales_(inlineScales),
          trigger_(trigger), counterHeight_(counterHeight), meter_(meter), trend_(trend) {}
    void draw();
    static lv_area_t plotArea(const lv_area_t &frame, const Options &options) {
        const auto fitted = PlotFrame::fit(PlotFrame::plotWidth(lv_area_get_width(&frame)),
                                           PlotFrame::plotHeight(lv_area_get_height(&frame), options.showsSpectrum()), options.usesSquareGrid());
        const int x = frame.x1 + PlotFrame::Left + fitted.x, y = frame.y1 + PlotFrame::topInset(options.showsSpectrum()) + fitted.y;
        return {x, y, x + fitted.width - 1, y + fitted.height - 1};
    }

private:
    void grid();
    // A channel's trace colour at its brightness (GitHub #86), once a layer: the marks, tags and
    // labels keep the channel's own colour (Palette::channels).
    uint32_t traceColor(unsigned channel) const;
    void recordGaps(const RecordGaps &gaps);      // The window's parts outside the record (record_edges.cpp).
    void recordGapLabels(const RecordGaps &gaps);
    void traces();
    void meterTrace();
    // A valid trend copy, a rolling frame on show, the record's own view (home, not held at the next
    // time/div): drawn from the copy's points, placed by the copy itself, not from the frame's means.
    bool trendShown() const;
    RecordGaps trendGaps() const; // The part of the window before the copy's first point.
    void trendTrace(unsigned channel, uint32_t color, uint8_t opacity, unsigned width); // The band and the mean line.
    void trendMeter();                                                                // The DMM's, as meterTrace's own scale.
    // The DMM trace's plot rows per division: the shown grid's (8, or 5 on the square grid).
    double meterDivision() const {
        return double(model_.viewport().height - 1) / PlotFrame::verticalDivisions(model_.options().usesSquareGrid());
    }
    // The DMM trace's zero in plot rows (MeterTraceOptions::position), unrounded.
    double meterZero() const {
        return double(model_.viewport().height - 1) / 2 -
               double(model_.options().meter.position) / MeterTraceOptions::PositionSteps * meterDivision();
    }
    void glow(unsigned channel);
    void density(unsigned channel); // A graded channel's density plane, from its own palette (GitHub #85).
    bool densityShown(unsigned channel) const; // Graded with levels to draw: no trace, no glow over it.
    void spectrum();
    void persistence();
    void markers();
    void cursors();
    void scales();
    void trace(const Trace &trace, uint32_t color, uint8_t opacity, unsigned width, Style style,
               bool center = false);
    void xy(const Point *points, unsigned count, uint32_t color, uint8_t opacity, unsigned width,
            Style style);
    void text(const char *text, int x, int y, uint32_t color, int width = 90, bool solid = false, unsigned size = 12);
    void tag(const char *text, int x, int y, uint32_t foreground, uint32_t background);
    void fill(const lv_area_t &box, uint32_t color);
    void line(int x1, int y1, int x2, int y2, uint32_t color, uint8_t opacity = 255, bool dashed = false, unsigned width = 1);
    void cursorLine(CursorLine name, const char *label, int x1, int y1, int x2, int y2, int tagX, int tagY, uint32_t color);
    void triangle(Point a, Point b, Point c, uint32_t color);
    void zeroTag(unsigned channel, int zero, int centre, int bottom, bool math = false);
    void limitBadge(int y, int limit, int h, uint32_t color); // TriggerMark::limit beside the marker at y.
    lv_layer_t *layer_;
    lv_area_t frame_, area_; // area_: the plot; drawing coordinates are relative to its corner.
    Model &model_;
    const Palette &palette_;
    bool inlineScales_;
    TriggerMark trigger_;
    int counterHeight_;
    SpectrumLabels spectrumLabels_{}; // The FFT view's labels, set by spectrum() before its cursors().
    const dmm::ReadingTrace *meter_;
    const scope::TrendView *trend_;
    bool meterAbove_ = false, meterBelow_ = false; // meterTrace's line beyond the plot's top, bottom (markers).
};
class Path {
public:
    Path(lv_layer_t *layer, const lv_area_t &area, uint32_t color, uint8_t opacity, unsigned width,
         Statistics &statistics);
    ~Path() { flush(false); }
    void vertex(int x, int y);
    void gap();

private:
    void flush(bool keepLast);
    lv_layer_t *layer_;
    const lv_area_t &area_;
    lv_draw_line_dsc_t descriptor_;
    lv_point_precise_t points_[64];
    unsigned count_ = 0;
    Statistics &statistics_;
};
} // namespace openosc::plot
