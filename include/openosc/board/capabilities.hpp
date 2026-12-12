#pragma once
#include <cstdint>

namespace openosc::board {
// The generator each board has: ZT703S DAC2/TIM13 on PA6, ZT706S an external module on USART3.
enum class GeneratorDriver : uint8_t { Dac, SerialModule };
// The display class of the board's DMM controller (DTM0660): its manual's count figure, which sets the
// range full scales (measurement/dmm/ranges.cpp) and the bar/dial scale (measurement/dmm/scale.hpp).
enum class DmmCounts : uint8_t { Counts25000, Counts66000 };
// What this build can actually drive. Installed hardware is not enough: a feature
// stays off until its driver exists and its contract is known.
struct Capabilities {
    GeneratorDriver generator;
    bool dmmSerialOutput;
    // ZT706S: CH1 through both ADCs in opposite clock phase (control bits 8/11, TIM1 CC3P) at twice
    // the word rate, the factory's 10/25 ns interleave. The ZT703S updater (08049B10) is empty.
    bool adcInterleave;
    DmmCounts dmmCounts;
    // ZT703S: the same two-ADC interleave of CH1, chosen by the user (Settings > Device > Performance >
    // Interleave CH1, off by default) on every run mode; its own offset calibration, no ZT706S curves.
    bool selectableInterleave;
    // ZT703S: Measurement > Diode tones (GitHub #49) through the buzzer of a connected Wireless Module.
    bool diodeTones;
    // Equivalent time (EquivalentTimeRule): a repetitive signal's record on a grid finer than the ADC's
    // samples, folded from many triggered records by the trigger edge's measured place within its sample
    // period. The time such a record spans, 0 where the board has none. ZT-702S: 2048 points of the
    // 240 MHz timer's 4.17 ns, where the ADC samples at 34.3 MS/s.
    uint32_t equivalentTimeNs = 0;
    constexpr bool interleaveControl() const { return adcInterleave || selectableInterleave; }
    constexpr bool equivalentTime() const { return equivalentTimeNs != 0; }
};
} // namespace openosc::board
