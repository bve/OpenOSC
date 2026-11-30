#include "openosc/measurement/dmm/session.hpp"
#include <unity.h>

using openosc::dmm::History;

void setUp() {}
void tearDown() {}

void test_view_scrolls_and_expires() {
    History history;
    history.push(3, 0);
    history.push(-2, 100);
    const auto view = history.window(250000); // Default scale is 250 ms per column.
    const auto *reading = view.column(History::Columns - 2);
    TEST_ASSERT_NOT_NULL(reading);
    TEST_ASSERT_EQUAL_FLOAT(-2, reading->minimum);
    TEST_ASSERT_EQUAL_FLOAT(3, reading->maximum);
    TEST_ASSERT_NULL(view.column(History::Columns - 1));
    TEST_ASSERT_NULL(view.column(0));
    TEST_ASSERT_NULL(view.column(History::Columns));
    TEST_ASSERT_NULL(history.window(history.spanUs()).column(0));
}

void test_slot_rollover_preserves_readings_and_hold_marks() {
    History history;
    history.span(0);
    constexpr uint64_t rollover = ((uint64_t{1} << 32) * 10000000 + History::Columns - 1) / History::Columns;
    history.push(1, rollover - 41667);
    history.mark(rollover - 41667);
    history.push(2, rollover);
    const auto view = history.window(rollover);
    for (unsigned i = 0; i < 2; ++i) {
        const auto *reading = view.column(History::Columns - 2 + i);
        TEST_ASSERT_NOT_NULL(reading);
        TEST_ASSERT_EQUAL_FLOAT(i + 1, reading->minimum);
    }
    unsigned mark = 0;
    TEST_ASSERT_TRUE(history.markColumn(0, rollover, mark));
    TEST_ASSERT_EQUAL_UINT(History::Columns - 2, mark);
    history.span(1);
    const auto *reading = history.window(rollover).column(History::Columns - 1);
    TEST_ASSERT_NOT_NULL(reading);
    TEST_ASSERT_EQUAL_FLOAT(2, reading->maximum);
}

void test_rebin_preserves_gaps_and_combines_extrema() {
    History history;
    history.span(0);
    history.push(4, 125000);
    history.push(8, 166667);
    history.span(1); // Slots 3 and 4 now both belong to slot 1.
    const auto coarse = history.window(249999);
    TEST_ASSERT_NULL(coarse.column(History::Columns - 2));
    const auto *reading = coarse.column(History::Columns - 1);
    TEST_ASSERT_NOT_NULL(reading);
    TEST_ASSERT_EQUAL_FLOAT(4, reading->minimum);
    TEST_ASSERT_EQUAL_FLOAT(8, reading->maximum);
    history.span(0);
    const auto *level = history.window(166667).column(History::Columns - 1);
    TEST_ASSERT_NOT_NULL(level);
    TEST_ASSERT_EQUAL_FLOAT(6, level->minimum);
    TEST_ASSERT_EQUAL_FLOAT(6, level->maximum);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_view_scrolls_and_expires);
    RUN_TEST(test_slot_rollover_preserves_readings_and_hold_marks);
    RUN_TEST(test_rebin_preserves_gaps_and_combines_extrema);
    return UNITY_END();
}
