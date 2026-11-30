#include "openosc/platform/timer_plan.hpp"
#include <algorithm>
#include <cmath>
#include <unity.h>

using openosc::Rational;
using openosc::TimerPlan;

void setUp() {}
void tearDown() {}

void test_maximum_period_can_be_the_closest_rate() {
    TimerPlan plan;
    TEST_ASSERT_TRUE(TimerPlan::calculate(4294901761U, {1, 1}, plan, 65536));
    TEST_ASSERT_EQUAL_UINT16(65534, plan.prescaler);
    TEST_ASSERT_EQUAL_UINT16(65535, plan.reload);
}

void test_plan_matches_full_prescaler_search() {
    for (const unsigned minimum : {1U, 2U, 30U, 1000U}) {
        for (const Rational target : {Rational{1000, 1}, {6727487, 1000}, {41, 100}, {4000000, 3}}) {
            constexpr uint32_t clock = 200000000;
            if (target.value() * minimum > clock) continue;
            TimerPlan plan;
            TEST_ASSERT_TRUE(TimerPlan::calculate(clock, target, plan, minimum));
            TEST_ASSERT_TRUE(plan.reload + 1U >= minimum);
            const uint64_t divider = uint64_t(plan.prescaler + 1U) * (plan.reload + 1U);
            TEST_ASSERT_EQUAL_DOUBLE(double(clock) / divider, plan.actualHz.value());
            const double error = std::abs(plan.actualHz.value() - target.value());
            for (unsigned p = 1; p <= 65536; ++p) {
                const double period = std::clamp(clock / (p * target.value()), double(minimum), 65536.);
                for (double q : {std::floor(period), std::ceil(period)})
                    TEST_ASSERT_TRUE(error <= std::abs(clock / (p * q) - target.value()));
            }
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_maximum_period_can_be_the_closest_rate);
    RUN_TEST(test_plan_matches_full_prescaler_search);
    return UNITY_END();
}
