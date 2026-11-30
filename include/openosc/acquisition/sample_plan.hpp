#pragma once
#include "openosc/settings/run_mode.hpp"
#include "openosc/acquisition/analysis.hpp"
#include "openosc/acquisition/record_depths.hpp"
#include "openosc/acquisition/arena.hpp"
#include "openosc/acquisition/timebases.hpp"
#include <algorithm>
#include <numeric>

namespace openosc::scope {
struct SamplePlan {
    // At the rate cap the trigger freeze lands a few microseconds late; the ring keeps
    // this many points spare so the late DMA writes cannot overwrite the record's start.
    // Rings of half the arena or less are deeper than their record, so only a ring the
    // record fills (256K per channel, or the 512K budget) shortens it at full speed.
    static constexpr uint32_t FullSpeedHeadroom = AcquisitionArena::FullSpeedHeadroom;
    // A split ring (CaptureBuffer::split) has nothing spare past its capacity, so its headroom is the
    // time the freeze may land late at the capped rate: the comparator and the post-trigger timer are
    // serviced at priority 3, above USB and DMA. Each record's actual lateness is traced at the freeze.
    static constexpr uint32_t SplitStopNs = 18000;
    // In points at the plan's point rate (pointsPerTransfer x the transfer rate): the full-speed
    // headroom is FullSpeedHeadroom transfers, the split one SplitStopNs of points.
    static uint32_t headroom(const CaptureBuffer &buffer, uint32_t maximumPointRate) {
        if (!buffer.split()) return FullSpeedHeadroom * buffer.pointsPerTransfer();
        return uint32_t((uint64_t(maximumPointRate) * SplitStopNs + 999999999) / 1000000000);
    }
    static constexpr uint32_t durationPoints(Rational rate, uint32_t ms) {
        const uint64_t divisor = uint64_t(rate.denominator) * 1000;
        return uint32_t((uint64_t(rate.numerator) * ms + divisor - 1) / divisor);
    }
    uint32_t count = 0;
    Rational rate;
    // `depth` points per channel in a capture ring that surely holds `ringPoints`. `maximumRate` is
    // the DMA transfer rate; each transfer carries `pointsPerTransfer` points (InterleavedWords: 2),
    // so the points come at up to pointsPerTransfer x maximumRate and in groups of 4 x that (one
    // transfer per lane), and `headroom` is in points.
    static bool calculate(uint64_t timebaseNs, uint32_t depth, uint32_t maximumRate, uint32_t ringPoints, SamplePlan &out,
                          uint32_t headroom = FullSpeedHeadroom, uint32_t pointsPerTransfer = 1, uint32_t windowPoints = 0,
                          uint32_t videoSearchMs = 0, uint32_t videoMinimumDepth = 0) {
        const uint32_t granule = 4 * pointsPerTransfer;
        if (timebaseNs < 10 || timebaseNs > Timebases::SampledMaximum || !RecordDepth::valid(depth) || ringPoints < depth ||
            !maximumRate || maximumRate > MaximumSampleRate || (pointsPerTransfer != 1 && pointsPerTransfer != 2) ||
            depth % granule) return false;
        const uint64_t pointRate = uint64_t(maximumRate) * pointsPerTransfer;
        SamplePlan plan;
        plan.count = depth;
        uint64_t rateLimit = pointRate;
        if (videoSearchMs) {
            // Reserve sync history first, keeping at least the default record depth. Extra record
            // memory can extend the captured time without lowering the rate at a fast timebase.
            const uint32_t minimumDepth = std::clamp(videoMinimumDepth, granule, depth);
            const uint32_t minimumHistory = durationPoints({TriggerSettings::MinimumVideoRate, 1}, videoSearchMs);
            if (uint64_t(headroom) + minimumDepth + minimumHistory > ringPoints) return false;
            const uint32_t capacity = ringPoints - headroom;
            rateLimit = std::min(rateLimit, uint64_t(capacity - minimumDepth) * 1000 / videoSearchMs);
            if (!windowPoints) {
                // With no separate window budget, keep a screen's worth of samples after the history.
                const uint64_t spanNs = timebaseNs * 10 + uint64_t(videoSearchMs) * 1000000;
                rateLimit = std::min(rateLimit, uint64_t(capacity - granule) * 1000000000 / spanNs);
            }
        }
        // A separate window budget leaves extra samples for panning and zoom-out.
        const uint32_t visible = windowPoints ? std::clamp(windowPoints, granule, depth) : depth;
        uint64_t numerator = uint64_t(visible - 1) * 100000000;
        uint64_t denominator = timebaseNs;
        const bool limited = numerator > rateLimit * denominator;
        if (limited) {
            numerator = rateLimit;
            denominator = 1;
        }
        const uint64_t common = std::gcd(numerator,denominator);
        numerator/=common; denominator/=common;
        if (numerator>UINT32_MAX || denominator>UINT32_MAX) return false;
        plan.rate={uint32_t(numerator),uint32_t(denominator)};
        if (plan.rate.value()<2.0*pointRate/(65536.0*16384)) return false;
        if (videoSearchMs) {
            const uint32_t available = ringPoints - headroom - durationPoints(plan.rate, videoSearchMs);
            plan.count = std::min(depth, available & ~(granule - 1));
        } else if ((limited || visible < depth) && ringPoints - depth < headroom) {
            // The DMA must not overwrite the record's start while the trigger stop is being serviced.
            plan.count = ringPoints > headroom + granule ? (ringPoints - headroom) & ~(granule - 1) : granule;
        }
        out=plan;
        return true;
    }
};
}
