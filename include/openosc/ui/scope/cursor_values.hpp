#pragma once
#include <cstdint>

namespace openosc::plot {
// The arithmetic behind the actual cursor values (A, B, a, b) on plain numbers, so the host tests
// check it without a Model: Model::cursors() feeds it, and the movement popup reads the result.
struct CursorValues {
    // The record position (Q16 points) that reads 0 s: the trigger crossing; untriggered, the
    // pretrigger point when known; Roll, the newest point (the window's right edge, history to its
    // left negative); else the record's first point.
    static constexpr int64_t zeroQ16(bool rolling, bool triggered, bool pretriggerKnown, uint32_t samples,
                                     uint32_t triggerIndex, uint32_t pretrigger, uint16_t phaseQ16,
                                     int64_t rollShiftQ16 = 0) {
        if (rolling) return (samples ? int64_t(samples - 1) * 65536 : 0) + rollShiftQ16;
        if (triggered) return int64_t(triggerIndex) * 65536 - phaseQ16;
        if (pretriggerKnown) return int64_t(pretrigger) * 65536;
        return 0;
    }
    static constexpr double seconds(int64_t positionQ16, int64_t zeroQ16, double samplesPerSecond) {
        return double(positionQ16 - zeroQ16) / 65536 / samplesPerSecond;
    }
    // Volts of a code on a calibrated input behind its probe.
    static constexpr double volts(double codes, double zeroCode, double voltsPerCode, double probeNumerator,
                                  double probeDenominator) {
        return (codes - zeroCode) * voltsPerCode * probeNumerator / probeDenominator;
    }
    // The FFT's level at a row (thousandths from the top): dBFS from 0 to -80, or the magnitude in
    // codes with the top at maximum / 0.85.
    static constexpr double spectrumDecibels(unsigned permille) { return -80.0 * permille / 1000; }
    static constexpr double spectrumCodes(double maximum, unsigned permille) {
        return maximum / .85 * (1000 - int(permille)) / 1000;
    }
};
} // namespace openosc::plot
