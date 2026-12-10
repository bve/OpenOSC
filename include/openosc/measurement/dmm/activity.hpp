#pragma once
#include "openosc/measurement/dmm/function.hpp"
#include "openosc/measurement/dmm/ranges.hpp"
#include "openosc/measurement/dmm/resolution.hpp"
#include <cmath>
#include <cstdint>

namespace openosc::dmm {
// A DMM reading that moved enough to count as activity (GitHub #169, Settings > Power > Wake on
// measurement): a fresh reading at least Percent of its range's full scale (Ranges::current, the range
// the packet reports) from the reference, the last reading that counted or the baseline. The reference
// then moves to it, so a slow drift counts once each time it has gone that far, and quiet packets or a
// reading seen again (the same sequence) never count again.
// In one range the comparison is in the reading's own counts (Resolution::quantum), so the threshold is
// exact: ceil(full scale counts / 10), 2500 counts of the 2.5 V range, 1000 of 9.999 nF.
// Across a range change of the same function (AUTO hunting after the probes moved) and between OL and a
// value, it is in SI against Percent of the larger of the two full scales, with OL standing for its
// range's full scale (with its sign): probes put on a resistor after OL count, a reading that flickers
// to OL at the top of its range does not (GitHub #460). OL after OL never counts (the controller hunts
// the range on its OL packets); the newest OL becomes the reference. Continuity and the diode have no
// range table: a change between OL and a value counts there, a value after a value does not.
// A new baseline, without activity: the first reading, another function, input or meter REL, and the
// first reading after anything not usable. Not usable (the baseline is dropped): a reading the caller
// marks so (stale, an unconfirmed selection, HOLD of either kind, a thermocouple), no value and no OL (a
// blank, an unreadable one), an OL whose range is not known, no range table (temperature), above its
// range, and the DC/AC millivolt functions, whose open inputs pick up static and mains (the issue's
// reports).
class ActivityDetector {
public:
    static constexpr unsigned Percent = 10;
    // True when `reading` is activity. `usable`: the caller's verdict on its freshness and display.
    bool observe(const Result &reading, bool usable) {
        // An unusable reading drops the baseline at once, even when its packet was seen before (the
        // last packet going stale, HOLD): that packet then stays seen, so it never reseeds or counts.
        if (!usable) { armed_ = false; seen_ = true; sequence_ = reading.sequence; return false; }
        if (seen_ && reading.sequence == sequence_) return false; // Each packet once.
        seen_ = true;
        sequence_ = reading.sequence;
        Point point;
        if (!measure(reading, point)) { armed_ = false; return false; }
        if (!armed_ || !(point.signature == reference_.signature)) {
            armed_ = true; reference_ = point;
            return false;
        }
        if (!moved(reference_, point)) {
            // A range change or OL that did not count is the reference from now on: counts compare in
            // one range only, and the newest OL stands for the range the controller is in.
            if (point.open || point.range != reference_.range) reference_ = point;
            return false;
        }
        reference_ = point;
        return true;
    }
    void reset() { seen_ = armed_ = false; }
    bool armed() const { return armed_; } // A baseline is held (tests).

    static bool excluded(Function function) { return function == Function::MillivoltsDc || function == Function::MillivoltsAc; }

private:
    static constexpr uint8_t NoRange = 0xFF;
    struct Signature { // Compact: the controller keeps one detector (DTCM).
        uint8_t function = uint8_t(Function::Unknown);
        bool current = false, relative = false;
        bool operator==(const Signature &o) const {
            return function == o.function && current == o.current && relative == o.relative;
        }
    };
    struct Point {
        Signature signature;
        uint8_t range = NoRange; // Ranges::current's index; NoRange: continuity, the diode.
        bool open = false;       // OL.
        int32_t counts = 0, threshold = 0; // A value in a range: its counts and Percent of the range's.
        double si = 0, fullSi = 0;         // A range: the value (OL: the signed full scale) and the full scale.
    };
    static bool rangeless(Function function) { return function == Function::Continuity || function == Function::Diode; }
    static bool moved(const Point &from, const Point &to) {
        if (from.open && to.open) return false;
        if (to.range == NoRange) return from.open != to.open;
        if (from.range == to.range && !from.open && !to.open) {
            const int32_t delta = to.counts > from.counts ? to.counts - from.counts : from.counts - to.counts;
            return delta >= to.threshold;
        }
        const double full = from.fullSi > to.fullSi ? from.fullSi : to.fullSi;
        return std::fabs(to.si - from.si) >= full * Percent / 100;
    }
    static bool measure(const Result &reading, Point &point) {
        const Function function = Functions::identify(reading);
        if (function == Function::Unknown || excluded(function)) return false;
        point.signature.function = uint8_t(function);
        point.signature.current = reading.currentInput;
        point.signature.relative = reading.peerRelative;
        point.open = reading.primary.status == DataStatus::Overload;
        const bool value = reading.primary.valid() && std::isfinite(reading.primary.si);
        if (!point.open && !value) return false;
        if (rangeless(function)) return true;
        unsigned index = 0;
        const RangeInfo *range = Ranges::current(reading, &index);
        if (!range || !std::isfinite(range->maximumSi) || !(range->maximumSi > 0) || index >= NoRange) return false;
        point.range = uint8_t(index);
        point.fullSi = range->maximumSi;
        if (point.open) {
            point.si = reading.mainText[0] == '-' ? -range->maximumSi : range->maximumSi;
            return true;
        }
        const double quantum = Resolution::of(reading).quantum();
        if (!(quantum > 0) || !std::isfinite(quantum)) return false;
        // Above the range in whole counts: the decoded value and the range literal may differ by an
        // ULP at full scale (9.999 mF), which rounding to counts removes.
        const double full = std::round(range->maximumSi / quantum);
        const double scaled = std::round(reading.primary.si / quantum);
        if (!(full >= Percent && full < 1e9) || !std::isfinite(scaled) || !(std::fabs(scaled) <= full)) return false;
        point.counts = int32_t(scaled); // |scaled| <= full < 1e9.
        point.threshold = (int32_t(full) + int32_t(Percent) - 1) / int32_t(Percent);
        point.si = reading.primary.si;
        return true;
    }
    Point reference_;
    uint32_t sequence_ = 0;
    bool seen_ = false, armed_ = false;
};
} // namespace openosc::dmm
