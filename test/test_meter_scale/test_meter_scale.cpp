// AUTO's units/div for the Scope's DMM trace (include/openosc/ui/scope/meter_scale.hpp): the readings
// fit the shown grid's divisions, 8 or 5 on the square grid (GitHub #223).
#include "openosc/ui/scope/meter_scale.hpp"
#include <cstdint>
#include <unity.h>

using namespace openosc::plot;

void setUp() {}
void tearDown() {}

namespace {
constexpr unsigned Voltage = 0; // MeterScale::index(Quantity::Voltage)

// 0 .. 3 V with the zero on the middle line: 1 V/div spans 4 divisions above it on the 8-division
// grid, the square grid's 2.5 need 2 V/div.
void test_fit_follows_the_grid() {
    int8_t step = 0;
    TEST_ASSERT_TRUE(MeterScale::fit(Voltage, 0, 3, 0, 8, step));
    TEST_ASSERT_EQUAL_DOUBLE(1, MeterScale::perDivision(step));
    TEST_ASSERT_TRUE(MeterScale::fit(Voltage, 0, 3, 0, 5, step));
    TEST_ASSERT_EQUAL_DOUBLE(2, MeterScale::perDivision(step));
}
// The zero 2.5 divisions up: on the square grid that is its top line, so no scale leaves room above it
// (false, the largest); the 8-division grid still has 1.5 divisions there.
void test_zero_at_the_square_grid_top() {
    int8_t step = 0;
    TEST_ASSERT_FALSE(MeterScale::fit(Voltage, 1, 3, 2.5, 5, step));
    TEST_ASSERT_EQUAL_INT8(MeterScale::Spans[Voltage].highest, step);
    TEST_ASSERT_TRUE(MeterScale::fit(Voltage, 1, 3, 2.5, 8, step));
    TEST_ASSERT_EQUAL_DOUBLE(2, MeterScale::perDivision(step));
}
} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_fit_follows_the_grid);
    RUN_TEST(test_zero_at_the_square_grid_top);
    return UNITY_END();
}
