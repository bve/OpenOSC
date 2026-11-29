// Reduction::Adaptive's choice across records (include/openosc/ui/scope/adaptive_choice.hpp, GitHub #215).
#include "openosc/ui/scope/adaptive_choice.hpp"
#include <algorithm>
#include <cstdint>
#include <unity.h>

using namespace openosc::plot;

void setUp() {}
void tearDown() {}

namespace {
constexpr uint32_t Frame = 33; // ms between records, about 30 per second.
uint32_t lcg(uint32_t &state) { return state = state * 1664525u + 1013904223u; }

// Noise alone around the rule's edge (band ~ 2 * noise, an outlier now and then): before, every
// record decided afresh and the trace flipped. Now it settles on one form and stays.
void test_noise_at_the_edge_settles() {
    AdaptiveChoice choice;
    uint32_t state = 215, now = 0;
    unsigned flips = 0;
    bool last = choice.update(8, 16, 4, true, now);
    for (unsigned i = 0; i < 1000; ++i) {
        now += Frame;
        const int band = 13 + int(lcg(state) >> 29);      // 13 .. 20 around 2 * noise = 16
        const int excursion = 2 + int(lcg(state) >> 27) % 22; // 2 .. 23, above 2 * noise + 4 = 20 at times.
        const bool mean = choice.update(8, band, excursion, true, now);
        flips += mean != last;
        last = mean;
    }
    TEST_ASSERT_LESS_OR_EQUAL_UINT(1, flips);
}
// The same edge from Mean: one fall back to Peak, then it stays.
void test_noise_at_the_edge_from_mean() {
    AdaptiveChoice choice;
    uint32_t state = 703, now = 0;
    unsigned flips = 0;
    bool last = choice.update(8, 40, 4, true, now);
    TEST_ASSERT_TRUE(last);
    for (unsigned i = 0; i < 1000; ++i) {
        now += Frame;
        const bool mean = choice.update(8, 13 + int(lcg(state) >> 29), 2 + int(lcg(state) >> 27) % 22, true, now);
        flips += mean != last;
        last = mean;
    }
    TEST_ASSERT_EQUAL_UINT(1, flips);
}
// A flat trace (no column spans) has no edge: Mean.
void test_flat_trace_is_mean() {
    AdaptiveChoice choice;
    TEST_ASSERT_TRUE(choice.update(0, 0, 0, true, 0));
    TEST_ASSERT_TRUE(choice.update(0, 1, 4, true, Frame));
    TEST_ASSERT_FALSE(choice.update(0, 1, 5, true, 2 * Frame));
}
// A slow signal under its noise: Mean from the first record, and kept within the margin.
void test_clean_signal_is_mean_at_once_and_stays() {
    AdaptiveChoice choice;
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, 0));
    for (uint32_t i = 1; i < 100; ++i) // band and excursion inside the rule but not its margin.
        TEST_ASSERT_TRUE(choice.update(4, 8 + int(i % 2), 12, true, i * Frame));
}
// A pulse: Peak at once; Mean again only after CleanRecords clean records and the hold, which
// doubles while Mean keeps falling back soon and returns to HoldMs after a Mean that lasted.
void test_glitch_switches_to_peak_at_once() {
    AdaptiveChoice choice;
    uint32_t now = 0;
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, now));
    uint32_t hold = AdaptiveChoice::HoldMs;
    for (unsigned round = 0; round < 6; ++round) {
        TEST_ASSERT_FALSE(choice.update(4, 100, 40, true, now += Frame));
        hold = std::min(2 * hold, AdaptiveChoice::MaximumHoldMs);
        TEST_ASSERT_EQUAL_UINT32(hold, choice.hold);
        const uint32_t peak = now;
        for (unsigned i = 0; i < AdaptiveChoice::CleanRecords; ++i)
            TEST_ASSERT_FALSE(choice.update(4, 100, 3, true, now += Frame));
        TEST_ASSERT_FALSE(choice.update(4, 100, 3, true, now = peak + hold - 1));
        TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, now = peak + hold));
    }
    TEST_ASSERT_EQUAL_UINT32(AdaptiveChoice::MaximumHoldMs, choice.hold);
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, now += 8 * AdaptiveChoice::MaximumHoldMs));
    TEST_ASSERT_FALSE(choice.update(4, 100, 40, true, now += Frame));
    TEST_ASSERT_EQUAL_UINT32(AdaptiveChoice::HoldMs, choice.hold);
}
// A record that is not new (a repaint, a change of the view) keeps the choice.
void test_same_record_keeps_the_choice() {
    AdaptiveChoice choice;
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, 0));
    TEST_ASSERT_TRUE(choice.update(4, 100, 40, false, Frame));
    TEST_ASSERT_FALSE(choice.update(4, 100, 40, true, 2 * Frame));
    TEST_ASSERT_FALSE(choice.update(4, 100, 3, false, 2 * Frame + AdaptiveChoice::HoldMs));
}
// The edges: Mean at the margin, kept up to the rule's own limit, Peak one code beyond it.
void test_thresholds() {
    AdaptiveChoice choice;
    TEST_ASSERT_TRUE(choice.update(8, 40, 18, true, 0));        // excursion + max(2, 8 / 4) = 2 * 8 + 4
    TEST_ASSERT_TRUE(choice.update(8, 40, 20, true, Frame));    // 2 * noise + 4
    TEST_ASSERT_TRUE(choice.update(8, 16, 4, true, 2 * Frame)); // band = 2 * noise
    TEST_ASSERT_FALSE(choice.update(8, 40, 21, true, 3 * Frame));
    choice.reset();
    TEST_ASSERT_FALSE(choice.update(8, 40, 19, true, 0)); // Within the rule, not its margin.
    choice.reset();
    TEST_ASSERT_FALSE(choice.update(16, 35, 4, true, 0)); // Margin 16 / 4 = 4: band 36 needed.
    choice.reset();
    TEST_ASSERT_TRUE(choice.update(16, 36, 4, true, 0));
}
// The hold counts from the last record that needed Peak, across the wrap of the millisecond clock;
// a record inside the rule but not its margin starts the clean records again.
void test_hold_time_and_clean_run() {
    AdaptiveChoice choice;
    uint32_t now = UINT32_MAX - 100;
    TEST_ASSERT_FALSE(choice.update(4, 100, 40, true, now));
    for (unsigned i = 0; i < AdaptiveChoice::CleanRecords; ++i)
        TEST_ASSERT_FALSE(choice.update(4, 100, 3, true, now + 10 * i));
    TEST_ASSERT_FALSE(choice.update(4, 100, 3, true, now + AdaptiveChoice::HoldMs - 1));
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, now + AdaptiveChoice::HoldMs));
    TEST_ASSERT_FALSE(choice.update(4, 100, 40, true, now += 2 * AdaptiveChoice::HoldMs));
    for (unsigned i = 1; i < AdaptiveChoice::CleanRecords; ++i)
        TEST_ASSERT_FALSE(choice.update(4, 100, 3, true, now += AdaptiveChoice::HoldMs));
    TEST_ASSERT_FALSE(choice.update(4, 9, 3, true, now += AdaptiveChoice::HoldMs)); // Not clean.
    for (unsigned i = 1; i < AdaptiveChoice::CleanRecords; ++i)
        TEST_ASSERT_FALSE(choice.update(4, 100, 3, true, now += Frame));
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, true, now += Frame));
}
// reset(): the next record decides at once, with the margin.
void test_reset_decides_afresh() {
    AdaptiveChoice choice;
    TEST_ASSERT_FALSE(choice.update(4, 100, 40, true, 0));
    choice.reset();
    TEST_ASSERT_TRUE(choice.update(4, 100, 3, false, Frame));
    choice.reset();
    TEST_ASSERT_FALSE(choice.update(4, 9, 3, true, 2 * Frame)); // Inside the rule, not its margin.
}
} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_noise_at_the_edge_settles);
    RUN_TEST(test_noise_at_the_edge_from_mean);
    RUN_TEST(test_flat_trace_is_mean);
    RUN_TEST(test_clean_signal_is_mean_at_once_and_stays);
    RUN_TEST(test_glitch_switches_to_peak_at_once);
    RUN_TEST(test_same_record_keeps_the_choice);
    RUN_TEST(test_thresholds);
    RUN_TEST(test_hold_time_and_clean_run);
    RUN_TEST(test_reset_decides_afresh);
    return UNITY_END();
}
