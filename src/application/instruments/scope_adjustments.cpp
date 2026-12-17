#include "openosc/application/controller.hpp"
#include "openosc/acquisition/trigger_level.hpp"
#include "openosc/data/decimal.hpp"
#include "openosc/ui/scope/display_scale.hpp"
#include "openosc/ui/scope/format.hpp"
#include "openosc/ui/scope/math_scale.hpp"
#include <cstdio>
#include <cstring>

namespace openosc {
bool ApplicationController::scopeAdjustmentsEnabled() const {
    return prefs_.scopeAdjustmentPopups && scopeScreen();
}
// A pop-up belongs to the screen in front (a screen change dismisses it): only that screen's choice matters.
void ApplicationController::dismissDisabledAdjustment() {
    const bool enabled = state_.mode == MeasurementMode::Multimeter ? prefs_.meterAdjustmentPopups : prefs_.scopeAdjustmentPopups;
    if (!enabled) view_.dismissAdjustment();
}

[[gnu::noinline]] bool ApplicationController::scopeAdjustment(const char *title, double value, const char *unit, uint32_t now,
                                            const char *suffix, unsigned channel) {
    char number[32];
    char text[40];
    if (!std::strcmp(unit, "dBFS")) {
        if (!Decimal::fixed(value, 2, number, sizeof number)) return false;
        std::snprintf(text, sizeof text, "%s dBFS", number);
    } else {
        if (!plot::Format::quantity(value, unit, number, sizeof number, 5)) return false;
        const size_t length = std::strlen(number), unitLength = std::strlen(unit);
        // Use the SI glyph for micro in this label. The shared formatter emits ASCII for other consumers.
        if (length > unitLength && number[length - unitLength - 1] == 'u')
            std::snprintf(text, sizeof text, "%.*sµ%s%s", int(length - unitLength - 1), number, unit, suffix);
        else std::snprintf(text, sizeof text, "%s%s", number, suffix);
    }
    return channel < 2 ? scopeChannelAdjustment(channel, title, text, now) : view_.showAdjustment(title, text, now);
}

[[gnu::noinline]] bool ApplicationController::scopeChannelAdjustment(unsigned channel, const char *title, const char *value,
                                                                     uint32_t now, bool editor) {
    char caption[88];
    std::snprintf(caption, sizeof caption, "CH%u  %s", view_.channelView().number(channel), title);
    return view_.showAdjustment(caption, value, now, editor);
}

[[gnu::noinline]] void ApplicationController::scopeChoiceAdjustment(const char *title, const char *value, uint32_t now,
                                                                     bool editor, unsigned channel) {
    char caption[88];
    if (data_.scopeHeld()) {
        i18n::format<TextId::AdjustmentForRun>(caption, sizeof caption, title);
        title = caption;
    }
    if (channel < 2) scopeChannelAdjustment(channel, title, value, now, editor);
    else view_.showAdjustment(title, value, now, editor);
}

[[gnu::noinline]] void ApplicationController::scopeCouplingAdjustment(unsigned channel, uint32_t now) {
    constexpr unsigned row = ui::ChannelEditor::Coupling;
    char value[8];
    channelEditor_.optionName(row, channelEditor_.option(row), value, sizeof value);
    scopeChoiceAdjustment(tr(TextId::Coupling), value, now, true, channel);
}

[[gnu::noinline]] void ApplicationController::scopeTriggerChoiceAdjustment(unsigned row, uint32_t now) {
    char value[80];
    triggerEditor_.optionName(row, triggerEditor_.option(row), value, sizeof value);
    scopeChoiceAdjustment(tr(triggerEditor_.nameId(row)), value, now, true);
}

[[gnu::noinline]] void ApplicationController::scopePositionAdjustment(unsigned channel, const plot::Options &options, bool held, uint32_t now) {
    const double divisions = options.mode == plot::Mode::XY && channel == 0
        ? plot::PlotFrame::HorizontalDivisions : plot::PlotFrame::DefaultVerticalDivisions;
    const auto &model = view_.waveform().model();
    if (channel == plot::MathView::TraceIndex) {
        if (model.hasFrame() && model.mathPerDivision() > 0) {
            const double shift = (500 - options.mathView.positionPermille) * divisions / 1000;
            scopeAdjustment("MATH", shift * model.mathPerDivision(), model.metadata().channels[0].calibrated ? "V" : "cnt", now);
        }
        return;
    }
    const auto &metadata = held && model.hasFrame() ? model.metadata() : data_.scopeMetadata();
    const auto &input = metadata.channels[channel];
    const auto &display = options.channels[channel];
    const double analog = (80 - input.analogPosition) * divisions / 160;
    const double digital = (500 - display.positionPermille) * divisions / 1000;
    const double shift = analog + digital;
    const double value = input.calibrated ? shift * plot::DisplayScale::channel(input, display).perDivision : shift;
    scopeAdjustment(tr(TextId::CardPosition), value, input.calibrated ? "V" : "div", now, "", channel);
}

[[gnu::noinline]] void ApplicationController::scopePanAdjustment(int32_t pan, uint32_t now) {
    const auto &model = view_.waveform().model();
    const auto &frame = model.metadata();
    if (!model.hasFrame() || frame.samples < 2 || !frame.samplesPerSecond.valid()) return;
    const double seconds = double(pan) / plot::Options::PanFull * (frame.samples - 1) / frame.samplesPerSecond.value();
    scopeAdjustment(tr(TextId::ControlsPan), seconds, "s", now);
}

[[gnu::noinline]] bool ApplicationController::scopePretriggerAdjustment(unsigned position, uint32_t now) {
    char title[88], percent[16];
    std::snprintf(percent, sizeof percent, "%u.%u%%", position / 10, position % 10);
    if (data_.scopeHeld()) i18n::format<TextId::PretriggerForRun>(title, sizeof title, percent);
    else i18n::format<TextId::PretriggerValue>(title, sizeof title, percent);
    // Same relative-to-center convention as TIMebase:OFFSet. The plot spans ten divisions.
    const double seconds = (500 - int(position)) * double(data_.scopeRequest().timebaseNs) / 1e11;
    return scopeAdjustment(title, seconds, "s", now);
}

[[gnu::noinline]] void ApplicationController::scopeTriggerAdjustment(unsigned channel, int level, uint32_t now) {
    const auto &input = data_.scopeMetadata().channels[channel];
    const bool volts = input.calibrated && input.probeDenominator;
    scopeAdjustment(tr(TextId::Level), volts ? scope::TriggerLevel::shownVolts(level, input) : level,
                    volts ? "V" : "cnt", now, "", channel);
}

[[gnu::noinline]] void ApplicationController::scopeMathScaleAdjustment(const plot::MathView &math, uint32_t now) {
    const auto &input = view_.waveform().model().metadata().channels[0];
    if (input.calibrated) {
        const double scale = plot::MathScale::volts(math.scaleStep) * input.probeNumerator / input.probeDenominator;
        scopeAdjustment("MATH", scale, "V", now, "/div");
    } else scopeAdjustment("MATH", math.gainPercent, "%", now);
}

[[gnu::noinline]] void ApplicationController::scopeCursorAdjustment(uint32_t now) {
    const auto &model = view_.waveform().model();
    const auto &options = model.options();
    const auto line = cursors_.line();
    if (!model.hasFrame() || line == plot::CursorLine::None) return;
    const bool spectrum = options.mode == plot::Mode::Spectrum;
    if (spectrum && !model.spectrumCurrent()) return;
    const auto readout = model.cursors();
    const char *title = plot::CursorControl::lineName(line, spectrum);
    if (line == plot::CursorLine::TimeA || line == plot::CursorLine::TimeB) {
        const bool isA = line == plot::CursorLine::TimeA;
        if (spectrum && readout.frequencyValid)
            scopeAdjustment(title, isA ? readout.frequencyA : readout.frequencyB, "Hz", now);
        else if (readout.timeValid)
            scopeAdjustment(title, isA ? readout.timeA : readout.timeB, "s", now);
        return;
    }
    const bool isA = line == plot::CursorLine::LevelA;
    const unsigned channel = spectrum ? options.spectrum.channel : options.cursors.channel;
    if (readout.decibelsValid)
        scopeAdjustment(title, isA ? readout.levelADecibels : readout.levelBDecibels, "dBFS", now);
    else if (readout.voltsValid)
        scopeAdjustment(title, isA ? readout.levelAVolts : readout.levelBVolts, spectrum ? "Vpk" : "V", now, "", channel);
    else if (readout.codesValid)
        scopeAdjustment(title, isA ? readout.levelACodes : readout.levelBCodes, "cnt", now, "", channel);
}
} // namespace openosc
