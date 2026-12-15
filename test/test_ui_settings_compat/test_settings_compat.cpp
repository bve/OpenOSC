// settings.json written by other firmware (a newer build, or a prototype) in the preferences file:
// a choice this firmware does not have keeps that setting's default, and the rest of the file is
// still taken. Switching firmware is never a reason to lose the settings.
#include "openosc/settings/preferences_json.hpp"
#include <cstring>
#include <string>
#include <unity.h>

using namespace openosc;

namespace {
char buffer[32768];

// A file with values away from the defaults, so the test sees that they were kept.
Preferences changed() {
    Preferences prefs;
    prefs.brightness = 33;
    prefs.meter.face = 2;
    prefs.meterFunction = 2; // resistance
    prefs.meter.rangeFunction = 2;
    return prefs;
}
std::string encode(const Preferences &prefs) {
    const size_t bytes = PreferencesJson::encode(prefs, buffer, sizeof buffer);
    TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
    return std::string(buffer, bytes);
}
Preferences parse(const std::string &json) {
    Preferences prefs;
    TEST_ASSERT_TRUE_MESSAGE(PreferencesJson::parse(json.data(), json.size(), prefs), "settings refused");
    TEST_ASSERT_TRUE(prefs.valid());
    return prefs;
}
std::string replaced(std::string json, const std::string &from, const std::string &to) {
    const auto at = json.find(from);
    TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, from.c_str());
    return json.replace(at, from.size(), to);
}
void assertKept(const Preferences &read) {
    TEST_ASSERT_EQUAL_UINT32(33, read.brightness);
    TEST_ASSERT_EQUAL_UINT32(2, read.meter.face);
}
} // namespace

void setUp() {}
void tearDown() {}

void test_unknown_meter_function_keeps_the_file() {
    const auto json = replaced(encode(changed()), "\"function\": \"resistance\"", "\"function\": \"future_function\"");
    const auto read = parse(json);
    assertKept(read);
    TEST_ASSERT_EQUAL_UINT32(Preferences{}.meterFunction, read.meterFunction);
    TEST_ASSERT_EQUAL_UINT32(2, read.meter.rangeFunction);
}

void test_unknown_range_function_keeps_the_file() {
    const auto json = replaced(encode(changed()), "\"range_function\": \"resistance\"", "\"range_function\": \"future_function\"");
    const auto read = parse(json);
    assertKept(read);
    TEST_ASSERT_EQUAL_UINT32(2, read.meterFunction);
    TEST_ASSERT_EQUAL_UINT32(MeterFunctionCount, read.meter.rangeFunction); // Unknown: not restored.
}

void test_wrong_type_still_refuses_the_file() {
    Preferences prefs;
    const auto json = replaced(encode(changed()), "\"function\": \"resistance\"", "\"function\": 7");
    TEST_ASSERT_FALSE(PreferencesJson::parse(json.data(), json.size(), prefs));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_unknown_meter_function_keeps_the_file);
    RUN_TEST(test_unknown_range_function_keeps_the_file);
    RUN_TEST(test_wrong_type_still_refuses_the_file);
    return UNITY_END();
}
