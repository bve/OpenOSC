#pragma once
#include "openosc/board/capabilities.hpp"
#include <cstdint>

namespace openosc::scope {
enum class EquivalentTimeMode : uint8_t { Off, Auto };
// Equivalent time (Capabilities::equivalentTimeNs): the board's capture folds the triggered records of a
// repetitive signal into one record on a finer grid and publishes that in their place
// (FrameMetadata::equivalentTime, at the grid's rate in samplesPerSecond), so every view, readout and
// transfer takes it as any other record. What it needs of a request, as blockers: none, it may run. The
// capture still shows the plain records until the grid is filled, and whenever a trigger's phase did not
// come in (a forced or untriggered record, a signal locked to the sample clock).
struct EquivalentTimeRule {
    enum Blocker : uint32_t { Board = 1, Off = 2, Timebase = 4, Rolling = 8, Trigger = 16, Internal = 32 };
    struct Inputs {
        uint64_t timebaseNs;
        bool rolling, internal, edge; // edge: an edge trigger, the comparator's own event.
    };
    static constexpr uint64_t Divisions = 10; // The screen's width (SamplePlan).
    // The folded record is short: it must cover the screen.
    static constexpr bool timebase(const board::Capabilities &board, uint64_t timebaseNs) {
        return timebaseNs && timebaseNs * Divisions <= board.equivalentTimeNs;
    }
    static constexpr uint32_t blockers(const board::Capabilities &board, EquivalentTimeMode mode, const Inputs &in) {
        if (!board.equivalentTime()) return Board;
        return (mode == EquivalentTimeMode::Auto ? 0U : uint32_t(Off)) | (timebase(board, in.timebaseNs) ? 0U : uint32_t(Timebase)) |
               (in.rolling ? uint32_t(Rolling) : 0U) | (in.edge ? 0U : uint32_t(Trigger)) | (in.internal ? uint32_t(Internal) : 0U);
    }
};
} // namespace openosc::scope
