// The key that wakes the backlight (GitHub #388): any key only wakes a dark screen, MENU a dimmed one.
#include "openosc/platform/idle_policy.hpp"
#include <unity.h>

using namespace openosc;

void setUp() {}
void tearDown() {}

void test_wake_key() {
    IdleSettings settings;
    settings.dimPercent = 0; // Dark: any key only wakes, as before.
    TEST_ASSERT_TRUE(settings.wakeTakesKey(true, 65, Keypad::F1));
    settings.dimPercent = 10; // Dimmed: MENU only wakes, the other keys act.
    TEST_ASSERT_TRUE(settings.wakeTakesKey(true, 65, Keypad::Menu));
    TEST_ASSERT_FALSE(settings.wakeTakesKey(true, 65, Keypad::F1));
    TEST_ASSERT_FALSE(settings.wakeTakesKey(false, 65, Keypad::Menu)); // Awake: MENU acts.
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_wake_key);
    return UNITY_END();
}
