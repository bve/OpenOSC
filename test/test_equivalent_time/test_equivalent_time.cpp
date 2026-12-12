#include "openosc/acquisition/equivalent_time.hpp"
#include <initializer_list>
#include <unity.h>

using openosc::board::Capabilities;
using openosc::board::DmmCounts;
using openosc::board::GeneratorDriver;
using openosc::scope::EquivalentTimeMode;
using Rule = openosc::scope::EquivalentTimeRule;

namespace {
// A board that folds 2048 points of 4.17 ns (the ZT-702S's), and one that folds nothing.
constexpr Capabilities Folding{GeneratorDriver::Dac, false, false, DmmCounts::Counts25000, false, false, 8533};
constexpr Capabilities Plain{GeneratorDriver::Dac, false, false, DmmCounts::Counts25000, false, false};
constexpr Rule::Inputs Fast{100, false, false, true}; // 100 ns/div, an edge trigger, no Roll.
}

void setUp() {}
void tearDown() {}

void test_a_board_without_it_never_folds() {
    TEST_ASSERT_FALSE(Plain.equivalentTime());
    TEST_ASSERT_EQUAL_UINT32(Rule::Board, Rule::blockers(Plain, EquivalentTimeMode::Auto, Fast));
    TEST_ASSERT_EQUAL_UINT32(Rule::Board, Rule::blockers(Plain, EquivalentTimeMode::Off, Fast));
}

void test_auto_folds_what_off_does_not() {
    TEST_ASSERT_TRUE(Folding.equivalentTime());
    TEST_ASSERT_EQUAL_UINT32(0, Rule::blockers(Folding, EquivalentTimeMode::Auto, Fast));
    TEST_ASSERT_EQUAL_UINT32(Rule::Off, Rule::blockers(Folding, EquivalentTimeMode::Off, Fast));
}

void test_the_record_must_cover_the_screen() {
    // Ten divisions within 8533 ns: 500 ns/div and faster, not 1 us/div.
    for (const uint64_t timebase : {10ULL, 25ULL, 50ULL, 100ULL, 250ULL, 500ULL})
        TEST_ASSERT_EQUAL_UINT32(0, Rule::blockers(Folding, EquivalentTimeMode::Auto, {timebase, false, false, true}));
    for (const uint64_t timebase : {1000ULL, 2500ULL, 1000000ULL, 20000000000ULL})
        TEST_ASSERT_EQUAL_UINT32(Rule::Timebase, Rule::blockers(Folding, EquivalentTimeMode::Auto, {timebase, false, false, true}));
    TEST_ASSERT_EQUAL_UINT32(Rule::Timebase, Rule::blockers(Folding, EquivalentTimeMode::Auto, {0, false, false, true}));
}

void test_each_blocker_is_named() {
    TEST_ASSERT_EQUAL_UINT32(Rule::Rolling, Rule::blockers(Folding, EquivalentTimeMode::Auto, {100, true, false, true}));
    TEST_ASSERT_EQUAL_UINT32(Rule::Internal, Rule::blockers(Folding, EquivalentTimeMode::Auto, {100, false, true, true}));
    TEST_ASSERT_EQUAL_UINT32(Rule::Trigger, Rule::blockers(Folding, EquivalentTimeMode::Auto, {100, false, false, false}));
    TEST_ASSERT_EQUAL_UINT32(Rule::Off | Rule::Timebase | Rule::Rolling | Rule::Trigger | Rule::Internal,
                             Rule::blockers(Folding, EquivalentTimeMode::Off, {1000, true, true, false}));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_board_without_it_never_folds);
    RUN_TEST(test_auto_folds_what_off_does_not);
    RUN_TEST(test_the_record_must_cover_the_screen);
    RUN_TEST(test_each_blocker_is_named);
    return UNITY_END();
}
