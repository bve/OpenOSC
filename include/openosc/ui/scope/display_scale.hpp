#pragma once
#include "openosc/ui/scope/viewport.hpp"
#include "openosc/data/decimal.hpp"
#include <cstdio>

namespace openosc::plot {
// What one division of the plot stands for, including the probe, digital gain and zoom.
struct ChannelScale {
    double perDivision = 0;
    const char *unit = "V";
};
class DisplayScale {
public:
    static double nominalMillivolts(const scope::ChannelMetadata &metadata) {
        return double(metadata.millivoltsPerDivision) * metadata.probeNumerator / metadata.probeDenominator;
    }
    static ChannelScale channel(const scope::ChannelMetadata &metadata, const ChannelOptions &options) {
        if (!metadata.calibrated) return {3200.0 / options.gainPercent, "cnt"};
        const double millivolts = Axis::held(metadata, options) ? options.heldMillivoltsAtTip : nominalMillivolts(metadata);
        return {millivolts / (10.0 * options.gainPercent), "V"};
    }
    // A held record shown faster than its own time/div may have a Q16 span of few counts: exactly
    // the time/div asked for. Any other window, and one cut short or at its minimum: its span's own.
    static double secondsPerDivision(const Viewport &view, const scope::FrameMetadata &metadata, const Options &options) {
        if (options.heldTimebaseNs && options.heldTimebaseNs < metadata.timebaseNs &&
            !Viewport::heldTooShort(metadata, options) && view.spanQ16 == Viewport::requestedSpanQ16(metadata, options))
            return double(options.heldTimebaseNs) / 1e9 * options.zoomOut / options.zoom;
        return view.spanQ16 / 65536.0 / metadata.samplesPerSecond.value() / 10;
    }
    static const char *coupling(const scope::ChannelMetadata &metadata) {
        return metadata.coupling == scope::Coupling::Ac ? "AC" : "DC";
    }
    static void probe(const scope::ChannelMetadata &metadata, char *output, size_t capacity) {
        char number[16] = "?"; // The firmware's printf has no floating point.
        Decimal::fraction(uint64_t(metadata.probeNumerator) * 1000 / metadata.probeDenominator, 1000, number, sizeof number, 3);
        std::snprintf(output, capacity, "x%s", number);
    }
    // Whether the next capture's V/div (probe included) differs from the one the record is shown at:
    // its own, or the held V/div it already follows (issue #93).
    static bool voltsPending(const scope::FrameMetadata &record, const Options &options, const scope::FrameMetadata &next, unsigned c) {
        const auto &a = record.channels[c], &b = next.channels[c];
        const auto &o = options.channels[c];
        if (Axis::held(a, o))
            return o.heldMillivoltsAtTip != float(nominalMillivolts(b));
        return a.millivoltsPerDivision != b.millivoltsPerDivision || a.probeNumerator != b.probeNumerator ||
               a.probeDenominator != b.probeDenominator;
    }
    // Whether the next capture's time/div differs from the one the record is shown at: a held record
    // already follows the next time/div (Options::heldTimebaseNs, issue #7), so that one is not pending,
    // unless it is too short a part of the record to show (Viewport::heldTooShort).
    static bool timePending(const scope::FrameMetadata &record, const Options &options, const scope::FrameMetadata &next) {
        return Viewport::heldTooShort(record, options) ||
               (options.heldTimebaseNs ? options.heldTimebaseNs : record.timebaseNs) != next.timebaseNs;
    }
};
} // namespace openosc::plot
