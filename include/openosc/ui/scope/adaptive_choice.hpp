#pragma once
#include <algorithm>
#include <cstdint>

namespace openosc::plot {
// Reduction::Adaptive's choice for one channel, kept from record to record (GitHub #215). A
// record's noise (the median column span), band (the screen's high - low) and excursion (the
// largest high - low - |last - first| of a column) are whole codes; decided afresh each record,
// noise alone sits at band ~ 2 * noise and one outlying sample moves the excursion, so the trace
// flipped between its average and its extremes. Peak keeps a pulse: a record that fails the rule
// takes it at once. Mean needs the rule passed with a margin by CleanRecords fresh records in a
// row, at least `hold` after the last record that needed Peak. `hold` starts at HoldMs and doubles
// (up to MaximumHoldMs) when Mean falls back to Peak within a few holds, so rare outliers switch
// rarely; a Mean that lasted returns it to HoldMs. Another projection of the same record (a
// repaint) keeps the choice; reset() (a new transform: zoom, pan, scales, through
// Model::clearHistory, or a record taken while held) lets the next projection decide at once, with
// the margin.
struct AdaptiveChoice {
    static constexpr uint8_t CleanRecords = 8;
    static constexpr uint32_t HoldMs = 1500, MaximumHoldMs = 24000;
    bool mean = false, valid = false;
    uint8_t clean = 0;
    uint32_t peakAt = 0, meanAt = 0, hold = HoldMs;
    void reset() { valid = false; mean = false; clean = 0; }
    bool update(int noise, int band, int excursion, bool fresh, uint32_t now) {
        const int margin = noise ? std::max(2, noise / 4) : 0; // A flat trace has no edge to keep off.
        const bool keep = 2 * noise <= band && excursion <= 2 * noise + 4;
        const bool clear = 2 * noise + margin <= band && excursion + margin <= 2 * noise + 4;
        if (!valid) {
            valid = true;
            mean = clear;
            clean = 0;
            peakAt = meanAt = now;
            hold = HoldMs;
            return mean;
        }
        if (!fresh) return mean;
        if (!keep) {
            if (mean) hold = now - meanAt < 8 * hold ? std::min(2 * hold, MaximumHoldMs) : HoldMs;
            mean = false;
            clean = 0;
            peakAt = now;
            return mean;
        }
        if (mean) return mean;
        clean = clear ? uint8_t(std::min<unsigned>(clean + 1u, CleanRecords)) : 0;
        if (clean >= CleanRecords && now - peakAt >= hold) {
            mean = true;
            meanAt = now;
        }
        return mean;
    }
};
} // namespace openosc::plot
