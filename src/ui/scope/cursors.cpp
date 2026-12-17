#include "openosc/ui/scope/model.hpp"
#include "openosc/ui/scope/cursor_values.hpp"
#include <cmath>

namespace openosc::plot {
CursorReadout Model::cursors() const {
    CursorReadout out;
    // X-Y has no time axis, and its two axes are two channels. The waterfall has no cursors.
    if (!valid_ || options_.mode == Mode::XY || options_.mode == Mode::Waterfall)
        return out;
    const auto &cursor = options_.cursors;
    if (options_.mode==Mode::Spectrum) {
        if (cursor.time && spectrum().valid) {
            out.frequencyA=spectrumFrequency(cursor.xA); out.frequencyB=spectrumFrequency(cursor.xB);
            out.deltaFrequencyHz=out.frequencyB-out.frequencyA;
            out.frequencyValid=true;
        }
        if (cursor.voltage && spectrum().valid) {
            if (options_.spectrum.scale==scope::SpectrumScale::Dbfs) {
                out.levelADecibels=CursorValues::spectrumDecibels(cursor.yA); out.levelBDecibels=CursorValues::spectrumDecibels(cursor.yB);
                out.deltaDecibels=out.levelBDecibels-out.levelADecibels; out.decibelsValid=true;
            } else {
                out.levelACodes=CursorValues::spectrumCodes(spectrum().maximum, cursor.yA);
                out.levelBCodes=CursorValues::spectrumCodes(spectrum().maximum, cursor.yB);
                out.deltaCodes=out.levelBCodes-out.levelACodes; out.codesValid=true;
                const auto &source=metadata_.channels[options_.spectrum.channel];
                if (source.calibrated) {
                    out.levelAVolts=CursorValues::volts(out.levelACodes,0,source.voltsPerCode,source.probeNumerator,source.probeDenominator);
                    out.levelBVolts=CursorValues::volts(out.levelBCodes,0,source.voltsPerCode,source.probeNumerator,source.probeDenominator);
                    out.deltaVolts=out.levelBVolts-out.levelAVolts;
                    out.voltsValid=true;
                }
            }
        }
        return out;
    }
    if (cursor.time && (options_.mode == Mode::Time || options_.mode == Mode::SpectrumOverlay) &&
        viewport_.width > 1 && metadata_.samplesPerSecond.valid()) {
        const auto zero = CursorValues::zeroQ16(metadata_.rolling, metadata_.triggered, metadata_.pretriggerKnown,
                                                metadata_.samples, metadata_.triggerIndex, metadata_.pretrigger,
                                                viewport_.phaseQ16, viewport_.rollShiftQ16);
        const double rate = metadata_.samplesPerSecond.value();
        out.timeA = CursorValues::seconds(viewport_.position(cursorPixel(cursor.xA, viewport_.width - 1)), zero, rate);
        out.timeB = CursorValues::seconds(viewport_.position(cursorPixel(cursor.xB, viewport_.width - 1)), zero, rate);
        out.deltaSeconds = out.timeB - out.timeA;
        out.timeValid = std::isfinite(out.timeA) && std::isfinite(out.timeB) && std::isfinite(out.deltaSeconds);
        if (out.timeValid && out.deltaSeconds != 0) {
            out.reciprocalHz = 1 / std::abs(out.deltaSeconds);
            out.reciprocalValid = std::isfinite(out.reciprocalHz);
        }
    }
    const auto &channel = metadata_.channels[cursor.channel];
    if (cursor.voltage && channel.enabled && options_.channels[cursor.channel].visible &&
        axes_[cursor.channel].factor) {
        const auto &axis = axes_[cursor.channel];
        out.levelACodes = axis.code(cursorPixel(cursor.yA, viewport_.height - 1));
        out.levelBCodes = axis.code(cursorPixel(cursor.yB, viewport_.height - 1));
        out.deltaCodes = out.levelBCodes - out.levelACodes;
        out.codesValid = std::isfinite(out.deltaCodes);
        if (channel.calibrated) {
            out.levelAVolts = CursorValues::volts(out.levelACodes, channel.zeroCode, channel.voltsPerCode, channel.probeNumerator, channel.probeDenominator);
            out.levelBVolts = CursorValues::volts(out.levelBCodes, channel.zeroCode, channel.voltsPerCode, channel.probeNumerator, channel.probeDenominator);
            out.deltaVolts = out.levelBVolts - out.levelAVolts;
            out.voltsValid = std::isfinite(out.deltaVolts);
        }
    }
    return out;
}
} // namespace openosc::plot
