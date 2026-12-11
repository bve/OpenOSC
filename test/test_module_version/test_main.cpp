// The online update's version order (include/openosc/companion/module_update.hpp): x.y.z, then a dev build
// after its release, then the dev build's date and number; an unreadable or equal version is not newer.
#include "openosc/companion/module_update.hpp"
#include <unity.h>

using openosc::companion::module_update::newer;

void setUp() {}
void tearDown() {}

void test_order() {
    TEST_ASSERT_TRUE(newer("0.23.20-702s-dev.20261210.7", "0.23.20-702s-dev.20261210.6"));
    TEST_ASSERT_TRUE(newer("0.23.20-702s-dev.20261210.10", "0.23.20-702s-dev.20261210.9"));
    TEST_ASSERT_TRUE(newer("0.23.20-702s-dev.20261211.1", "0.23.20-702s-dev.20261210.9"));
    TEST_ASSERT_TRUE(newer("0.23.20-702s-dev.20261210.1", "0.23.20-702s"));
    TEST_ASSERT_TRUE(newer("0.23.21-702s", "0.23.20-702s-dev.20261210.7"));
    TEST_ASSERT_TRUE(newer("0.24.0", "0.23.99"));
    TEST_ASSERT_FALSE(newer("0.23.20-702s", "0.23.20-702s-dev.20261210.1"));
    TEST_ASSERT_FALSE(newer("0.23.20-702s-dev.20261210.7", "0.23.20-702s-dev.20261210.7"));
    TEST_ASSERT_FALSE(newer("", "0.23.20"));
    TEST_ASSERT_TRUE(newer("0.23.20", ""));
}

void test_unterminated() { // A header's version fills VersionBytes without a terminating zero.
    char full[40];
    std::memset(full, 0, sizeof full);
    std::memcpy(full, "0.23.20-702s-dev.20261210.123456", 32);
    full[32] = '9'; // Past VersionBytes: not read.
    TEST_ASSERT_FALSE(newer(full, "0.23.20-702s-dev.20261210.123456"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_order);
    RUN_TEST(test_unterminated);
    return UNITY_END();
}
