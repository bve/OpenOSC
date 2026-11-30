#include "openosc/ui/screens/scope_screen.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/ui/screens/screen_layout.hpp"
#include "openosc/ui/scope/format.hpp"
#include "openosc/ui/scope/display_scale.hpp"
#include "openosc/ui/scope/view_zoom.hpp"
#include "openosc/ui/scope/trace_move.hpp"
#include "openosc/acquisition/readouts.hpp"
#include <cstdio>
#include <cstring>

namespace openosc::ui {
void ScopeScreen::activate(const ApplicationState &state) {
    measurements_=state.scope.measurements.valid() ? state.scope.measurements : scope::ReadoutSelection{};
    host_.scopeFooter().selection(measurements_, state.scope.meterMeasurements.valid() ? state.scope.meterMeasurements
                                                                                    : scope::MeterReadoutSelection{});
    countersValid_=false; readoutsPainted_=false;
    valid_ = false;
    status_ = TextId::StatusWaitingForData;
    automatic_=calibrating_=false;
    host_.status(status_, StatusTone::Warning);
    // Closing a panel reactivates this screen: a trace still on display keeps its labels.
    const bool traced=host_.waveform().model().hasFrame();
    host_.elements().text(ElementId::Measurements, traced ? "" : tr(TextId::NoCompletedCapture));
    if (!traced) {
        host_.scopeFooter().clear();
        scope::FrameMetadata next;
        next.timebaseNs = state.scope.timebaseNs;
        for (unsigned c = 0; c < 2; ++c) { next.channels[c].millivoltsPerDivision = state.scope.millivoltsPerDivision[c]; next.channels[c].calibrated = true; }
        next_ = next;
    }
    cards();
}
void ScopeScreen::settings(const scope::FrameMetadata &next, unsigned channel, bool nextTrend) {
    next_ = next;
    nextTrend_ = nextTrend;
    select(channel);
    cards();
}
void ScopeScreen::context(unsigned channel, plot::Focus focus, bool panReverse, bool math) {
    if (channel_ != channel) valid_ = false;
    mathSelected_ = math;
    select(channel);
    focus_ = focus; panReverse_ = panReverse;
    cards();
    if (focus_ == plot::Focus::Zoom) zoomNote();
}
void ScopeScreen::meter(const Meter &meter) {
    if (meter.selected == meter_.selected && meter.perDivision == meter_.perDivision && !std::strcmp(meter.unit, meter_.unit) &&
        !std::strcmp(meter.function, meter_.function))
        return;
    meter_ = meter;
    cards();
}
void ScopeScreen::meterReadouts(const plot::MeterReadouts &readouts) {
    if (!host_.overlayActive()) host_.scopeFooter().meter(readouts);
}
void ScopeScreen::select(unsigned channel) {
    channel_ = channel < 2 ? channel : 0;
    host_.waveform().frontChannel(mathSelected_ ? plot::MathView::TraceIndex : channel_);
}
// The generator running beside the capture; while its DAC stream loads the bus, ", ADC max /2": the
// next captures' maximum sample rate is halved (a held record stays as it was captured). A view away
// from home (zoom, pan) keeps its marker in front of it (issue #111), in the GEN note's colour when
// both are on; a GEN note too wide for the plot beside it leaves out the ADC remark, then the shape.
void ScopeScreen::generator(const generator::Snapshot &output, bool captureHalved) {
    if (focus_ == plot::Focus::Zoom) { zoomNote(); return; }
    auto &widget = host_.waveform();
    char text[128], frequency[24]; // The view marker first, the GEN note after it: no buffer of its own (stack).
    plot::ViewZoom::marker(widget.options(), widget.model(), text, sizeof text);
    const size_t view = std::strlen(text);
    const bool gen = output.enabled && output.applied.actualHz.valid() &&
                     plot::Format::quantity(output.applied.actualHz.value(), "Hz", frequency, sizeof frequency, 3);
    const unsigned shape = unsigned(output.requested.shape);
    const int room = widget.noteRoom();
    for (unsigned detail = 3; detail-- > 0;) { // GEN as it is, without ", ADC max /2", without the shape.
        if (!gen) break;
        const char *name = shape < generator::ShapeCount ? tr(generator::ShapeTexts[shape]) : "?";
        char note[96];
        if (detail >= 2 && captureHalved) i18n::format<TextId::GeneratorNoteHalved>(note, sizeof note, name, frequency);
        else if (detail >= 1) i18n::format<TextId::GeneratorNoteShape>(note, sizeof note, name, frequency);
        else i18n::format<TextId::GeneratorNote>(note, sizeof note, frequency);
        std::snprintf(text + view, sizeof text - view, "%s%s", view ? "  " : "", note);
        if (Elements::textWidth(text, 12) <= room) break;
    }
    widget.note(text, gen ? host_.theme().generator : host_.theme().cursor);
}
// A valid trend copy under a rolling frame is a trend on show (AutoSetup's trials keep a held trend's copy
// but show their own frames): its elapsed time goes to the status pill, and the cards have no pending
// time/div (the record's own is shown). Running, the time is the clock since the record's first sample,
// a second at a time (the copy grows a point at a time, tens of seconds late in a long record); held,
// what it reached, or the copy's length (its ADC points) for one shown held from the start.
void ScopeScreen::trend(const scope::TrendView &copy, uint64_t nowUs) {
    const auto &model = host_.waveform().model();
    const bool trending = copy.sequence != 0 && model.hasFrame() && model.metadata().rolling;
    if (trending_ != trending) { trending_ = trending; cards(); }
    int32_t seconds = -1;
    if (trending && !statusHeld_ && nowUs >= copy.startUs) seconds = int32_t((nowUs - copy.startUs) / 1000000);
    else if (trending) seconds = trendSeconds_ >= 0 ? trendSeconds_ : copy.rate.valid() ? int32_t(copy.seconds()) : -1;
    if (trendSeconds_ != seconds) { trendSeconds_ = seconds; status(health_, statusHeld_); }
}
// Zoom & Pan (issue #96): its factor and what the arrows do, in place of the GEN note.
void ScopeScreen::zoomNote() {
    auto &widget = host_.waveform();
    char factor[16], text[128];
    plot::ViewZoom::shownFactor(widget.options(), widget.model(), factor, sizeof factor);
    i18n::format<TextId::ZoomNote>(text, sizeof text, factor, tr(panReverse_ ? TextId::ZoomLaterEarlier : TextId::ZoomEarlierLater));
    widget.note(text, host_.theme().cursor);
}
void ScopeScreen::cards() {
    auto &bar = host_.parameters();
    const auto &widget = host_.waveform();
    const auto &model = widget.model();
    const bool framed = model.hasFrame();
    const auto &shown = framed ? model.metadata() : next_;
    const auto &selected = shown.channels[channel_];
    const auto &view = host_.channelView(); // Each card names and tints its input by its on-screen slot.
    char scale[24], time[24], value[64], title[64], details[160];
    const bool mathReady = framed && model.storage().traces[plot::MathView::TraceIndex].enabled;
    // The DMM trace selected (F1/F2): its units/div in place of the channel's V/div.
    const bool meter = meter_.selected;
    auto scaleValue = mathSelected_ ? plot::ChannelScale{mathReady ? model.mathPerDivision() : 0, shown.channels[0].calibrated ? "V" : "cnt"}
        : plot::DisplayScale::channel(selected, framed ? model.options().channels[channel_] : plot::ChannelOptions{});
    if (meter) scaleValue = {meter_.perDivision, meter_.unit};
    if (!mathSelected_ || mathReady) plot::Format::quantity(scaleValue.perDivision, scaleValue.unit, scale, sizeof scale, 3);
    else std::snprintf(scale, sizeof scale, "--");
    const bool spectrum = widget.options().mode == plot::Mode::Spectrum;
    const double secondsPerDivision = framed && !spectrum
        ? plot::DisplayScale::secondsPerDivision(model.viewport(), shown) : shown.timebaseNs / 1e9;
    if (!(trending_ && !spectrum && plot::Format::steady(secondsPerDivision, 3, time, sizeof time)))
        plot::Format::quantity(secondsPerDivision, "s", time, sizeof time, 3);
    char probe[24], next[64] = "";
    plot::DisplayScale::probe(selected, probe, sizeof probe);
    if (mathSelected_ || meter) {
        const char *name = mathSelected_ ? "MATH" : "DMM";
        i18n::format<TextId::ScaleOf>(title, sizeof title, name);
        if (Elements::textWidth(title, 12) > ScreenLayout::ButtonWidth - 8)
            i18n::format<TextId::ScaleOf>(title, sizeof title, i18n::Variant::Short, name);
    } else {
        char channel[8];
        std::snprintf(channel, sizeof channel, "CH%u", view.number(channel_));
        i18n::format<TextId::ScaleOf>(title, sizeof title, channel);
    }
    // Keep the value row at the plotted scale. A waiting record can still be on screen after its
    // range changes. Show the next setting in the title until a record at that scale arrives.
    if (framed && !mathSelected_) {
        const bool volts = !meter && plot::DisplayScale::voltsPending(shown, widget.options(), next_, channel_);
        // A trend's time/div is its record's own, shown as it grows: none is pending for it or before it.
        const bool seconds = !trending_ && !nextTrend_ && plot::DisplayScale::timePending(shown, widget.options(), next_);
        char pendingVolts[16] = "", pendingTime[16] = "", both[40];
        if (volts) {
            const auto scaleNext = plot::DisplayScale::channel(next_.channels[channel_], plot::ChannelOptions{});
            plot::Format::quantity(scaleNext.perDivision, scaleNext.unit, pendingVolts, sizeof pendingVolts, 3);
        }
        if (seconds) plot::Format::quantity(next_.timebaseNs / 1e9, "s", pendingTime, sizeof pendingTime, 3);
        if (volts || seconds) {
            std::snprintf(both, sizeof both, "%s%s%s", pendingVolts, volts && seconds ? " " : "", pendingTime);
            i18n::format<TextId::NextScale>(next, sizeof next, both);
            const char *first = volts ? pendingVolts : pendingTime;
            if (Elements::textWidth(next, 12) <= ScreenLayout::ButtonWidth - 8)
                std::snprintf(title, sizeof title, "%s", next);
            else
                i18n::format<TextId::NextScale>(title, sizeof title, first);
        }
    }
    const char *mathCoupling = widget.options().mathView.removeDc ? "AC" : "DC";
    if (mathSelected_) std::snprintf(details, sizeof details, "MATH %s  %s %s", mathCoupling, scale, time);
    else if (meter) std::snprintf(details, sizeof details, "DMM %s  %s %s%s%s", meter_.function, scale, time, *next ? "  " : "", next);
    else std::snprintf(details, sizeof details, "CH%u %s %s  %s %s%s%s", view.number(channel_), plot::DisplayScale::coupling(selected), probe, scale, time, *next ? "  " : "", next);
    // Keep the font fixed. A wide pair uses two significant digits, then coarser unit prefixes
    // if needed (for example, "500mcnt" becomes "0.5cnt").
    std::snprintf(value, sizeof value, "%s %s", scale, time);
    for (bool coarse : {false, true}) {
        if (Elements::textWidth(value, 11) <= ScreenLayout::ButtonWidth - 8) break;
        if (!mathSelected_ || mathReady) plot::Format::quantity(scaleValue.perDivision, scaleValue.unit, scale, sizeof scale, 2, coarse);
        if (!(trending_ && !spectrum && plot::Format::steady(secondsPerDivision, 2, time, sizeof time)))
            plot::Format::quantity(secondsPerDivision, "s", time, sizeof time, 2, coarse);
        std::snprintf(value, sizeof value, "%s %s", scale, time);
    }
    bar.item(0, title, value, *next, true);
    // F2 Position: the channel it moves, with its coupling and probe; the DMM trace with its unit.
    const char *compactProbe = std::strcmp(probe, "x10000") == 0 ? "X10K" : probe;
    if (mathSelected_) std::snprintf(value, sizeof value, "MATH %s", mathCoupling);
    else if (meter) std::snprintf(value, sizeof value, "DMM %s", meter_.unit);
    else std::snprintf(value, sizeof value, "CH%u %s %s", view.number(channel_), plot::DisplayScale::coupling(selected), compactProbe);
    bar.item(1, TextId::CardPosition, value);
    static constexpr const char *modes[] = {"AUTO", "NORM", "SNGL"}; // Trigger mode annunciators.
    static constexpr TextId types[] = {TextId::CardTrigger, TextId::TriggerPulseWidth, TextId::TriggerRunt, TextId::CardRiseFall,
                                       TextId::TriggerVideo};
    // No channel shown (the DMM trace alone, plot::ChannelDisplay): Auto, of no channel.
    const bool source = plot::ChannelDisplay::shown(shown, widget.options(), 0) || plot::ChannelDisplay::shown(shown, widget.options(), 1);
    if (source) std::snprintf(value, sizeof value, "CH%u %s", view.number(unsigned(model.triggerChannel())), modes[unsigned(triggerMode_) % 3]);
    else std::snprintf(value, sizeof value, "%s", modes[0]);
    bar.item(2, types[unsigned(triggerType_)], value);
    if (focus_ == plot::Focus::Zoom) { // Zoom & Pan: F4 goes back to the card it came from.
        char factor[16];
        plot::ViewZoom::shownFactor(widget.options(), model, factor, sizeof factor);
        i18n::format<TextId::CardZoom>(value, sizeof value, factor);
        bar.item(3, TextId::Back, value);
    } else if (focus_ == plot::Focus::Cursor && model.cursorFocus() != plot::CursorLine::None)
        bar.item(3, TextId::CardCursor, plot::CursorControl::lineName(model.cursorFocus(), spectrum));
    else
        bar.item(3, TextId::CardAnalyze, widget.options().mode == plot::Mode::XY ? TextRef("XY") : spectrum ? TextRef("FFT")
                 : widget.options().mode == plot::Mode::SpectrumOverlay ? TextRef("Y-T+FFT") : TextRef(TextId::AnalyzeDisplay));
    // Selected, each card takes the colour of what it acts on (issue #21): F1 Scale and F2 Position
    // the selected channel's (the DMM trace's), F3 Trigger the source channel's, F4 Analyze/Cursor neutral.
    using Tint = ParameterBar::Tint;
    const auto channelTint = [&](unsigned c) { return c > 1 ? Tint::Neutral : view.slot(c) ? Tint::Channel2 : Tint::Channel1; };
    bar.tint(0, mathSelected_ ? Tint::Math : meter ? Tint::Meter : channelTint(channel_));
    bar.tint(1, mathSelected_ ? Tint::Math : meter ? Tint::Meter : channelTint(channel_));
    bar.tint(2, source ? channelTint(unsigned(model.triggerChannel())) : Tint::Neutral);
    bar.tint(3, Tint::Neutral);
    if (!host_.overlayActive()) bar.select(focus_ == plot::Focus::Zoom ? 3U : unsigned(focus_));
    host_.elements().text(ElementId::Details, details);
}
void ScopeScreen::update(const scope::FrameView &frame, bool held, unsigned selected, DataStatus health) {
    if (!frame.valid() || selected > 1 || host_.overlayActive()) return;
    auto &widget = host_.waveform();
    // A new frame for TRIG'D only when it is another record (or the first: sequence 0 included); the
    // controller passes the same leased record again for UI refreshes, which must not renew TRIG'D.
    const auto &m = frame.metadata();
    newFrame_ = !frameSeen_ || m.sequence != frameSequence_ || m.timestampUs != frameTimestampUs_;
    frameSeen_ = true; frameSequence_ = m.sequence; frameTimestampUs_ = m.timestampUs;
    // Single delivers a new acquisition already marked held. Count it before freezing the history.
    const bool freezeAfterFrame = held && newFrame_ && widget.options().graded();
    // It is projected unheld to count it, yet it is a held record: Auto HD/Peak decides it alone.
    if (freezeAfterFrame) widget.resetAdaptive();
    widget.held(held && !freezeAfterFrame);
    widget.setFrame(frame);
    if (freezeAfterFrame) widget.held(true);
    status(health, held);

    host_.scopeFooter().frame(widget.model()); // Every preset: the footer's six readouts (Legacy too).
    cards();
    if (focus_ == plot::Focus::Zoom) zoomNote(); // With the Back card: the factor this record shows.
    if (valid_ && held_ == held && channel_ == selected) return;
    valid_ = true;
    held_ = held;
    select(selected);
    host_.elements().text(ElementId::Measurements,"");
}
void ScopeScreen::nextFooterPage() {
    if (!host_.overlayActive()) host_.scopeFooter().nextPage();
}
// Values computed beside the waveform (ReadoutScheduler): never recomputed while painting a frame.
bool ScopeScreen::readouts(const scope::ReadoutResult &result, const ReadoutState &state) {
    if (!valid_ || host_.overlayActive()) return false;
    host_.scopeFooter().readouts(result, state);
    return readoutsPainted_ = true;
}
} // namespace openosc::ui
