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

// GitHub's release list as its API writes it: dev-702s first, ": " after each key, a body naming tag_name.
void test_release_tag() {
    static const char list[] = R"([{"url": "x", "tag_name": "dev-702s", "body": "see \"tag_name\": \"v9.9.9\""},)"
                               R"( {"tag_name": "v0.23.20-702s", "prerelease": true}, {"tag_name": "v0.23.19-702s"}])";
    const size_t pieces[] = {1, 7, sizeof list};
    for (size_t piece : pieces) {
        openosc::companion::module_update::ReleaseTag found;
        bool done = false;
        for (size_t at = 0; at < sizeof list - 1 && !done; at += piece)
            done = found.feed(list + at, at + piece < sizeof list - 1 ? piece : sizeof list - 1 - at);
        TEST_ASSERT_TRUE(done);
        TEST_ASSERT_EQUAL_STRING("v0.23.20-702s", found.tag());
    }
    openosc::companion::module_update::ReleaseTag none;
    TEST_ASSERT_FALSE(none.feed(R"([{"tag_name": "dev-702s"}])", 25));
    TEST_ASSERT_EQUAL_STRING("", none.tag());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_order);
    RUN_TEST(test_unterminated);
    RUN_TEST(test_release_tag);
    return UNITY_END();
}
