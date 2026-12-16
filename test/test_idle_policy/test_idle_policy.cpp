// The backlight timeout's choices (GitHub #436).
#include "openosc/platform/idle_policy.hpp"
#include <initializer_list>
#include <unity.h>

using namespace openosc;

void setUp() {}
void tearDown() {}

void test_minutes_are_offered_and_time_out() {
    for (uint32_t seconds : {300u, 600u, 1800u}) {
        IdleSettings settings;
        settings.backlightSeconds = seconds;
        TEST_ASSERT_TRUE(settings.valid());
        IdlePolicy policy;
        policy.configure(settings, 1000);
        TEST_ASSERT_FALSE(policy.poll(1000 + seconds * 1000 - 1, false).dimmed);
        TEST_ASSERT_TRUE(policy.poll(1000 + seconds * 1000, false).dimmed);
    }
    IdleSettings other;
    other.backlightSeconds = 3600;
    TEST_ASSERT_FALSE(other.valid());
}

void test_saved_for_older_builds_as_their_longest() {
    TEST_ASSERT_EQUAL_UINT32(0, IdleSettings::savedBacklight(0));
    TEST_ASSERT_EQUAL_UINT32(60, IdleSettings::savedBacklight(60));
    TEST_ASSERT_EQUAL_UINT32(120, IdleSettings::savedBacklight(120));
    TEST_ASSERT_EQUAL_UINT32(120, IdleSettings::savedBacklight(1800));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_minutes_are_offered_and_time_out);
    RUN_TEST(test_saved_for_older_builds_as_their_longest);
    return UNITY_END();
}
