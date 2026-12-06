#pragma once
#include "openosc/measurement/dmm/result.hpp"

namespace openosc::dmm {
// Settings > Display > DMM continuity, Beep + Flash: whether a reading is a closed circuit, for the
// screen's flash beside the meter's own beeper. The packet carries the continuity function (Kind) but
// not whether the beeper sounds now, so the reading decides: a resistance below FlashOhms. OL, no
// reading and any other function are open.
struct Continuity {
    // The meter chip's own beeper threshold is not established; 50 ohm is the common continuity
    // threshold of handheld meters of this class.
    static constexpr double FlashOhms = 50;
    static constexpr uint32_t FlashColor = 0xFFFF00; // The DMM body's background while closed.
    static constexpr uint32_t FlashInk = 0x000000;   // Every text and mark on the body while it flashes.
    static constexpr uint32_t FlashLine = 0x8C8C00;  // Separators and the bar's unlit segments meanwhile.
    static bool closed(const Result &result) {
        return result.kind == Kind::Continuity && result.primary.valid() &&
               result.primary.quantity == Quantity::Resistance && result.primary.si >= 0 && result.primary.si < FlashOhms;
    }
};
} // namespace openosc::dmm
