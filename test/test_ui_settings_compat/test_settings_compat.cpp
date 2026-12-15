// settings.json written by other firmware (a newer build, or a prototype) in the preferences file:
// a choice this firmware does not have keeps that setting's default, and the rest of the file is
// still taken. Switching firmware is never a reason to lose the settings.
#include "openosc/measurement/dmm/function.hpp"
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
    prefs.theme = Preferences::ThemeMode::BuiltinDefaults;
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

// Every other choice the file names: a value this firmware does not have keeps the rest of the file.
void test_unknown_choices_keep_the_file() {
    const char *const cases[][2] = {
        {"\"mode\": \"oscilloscope\"", "\"mode\": \"future_mode\""},
        {"\"theme\": \"builtin\"", "\"theme\": \"future_theme\""},
        {"\"battery\": \"icon\"", "\"battery\": \"future\""},
        {"\"controller\": \"enabled\"", "\"controller\": \"future\""},
        {"\"hold_ms\": 2000", "\"hold_ms\": 1234"},
        {"\"coupling\": \"dc\"", "\"coupling\": \"future\""},
        {"\"edge\": \"rising\"", "\"edge\": \"future\""},
        {"\"mode\": \"auto\"", "\"mode\": \"future\""},
        {"\"type\": \"edge\"", "\"type\": \"future\""},
        {"\"display\": \"primary\"", "\"display\": \"future\""},
        {"\"trend_span_s\": 60", "\"trend_span_s\": 7"},
        {"\"face\": \"segment\"", "\"face\": \"future\""},
        {"\"palette\": \"dark\"", "\"palette\": \"future\""},
        {"\"shape\": \"sine\"", "\"shape\": \"future\""},
        {"\"level\": \"dedicated\"", "\"level\": \"future\""},
        {"\"square_drive\": \"factory\"", "\"square_drive\": \"future\""},
        {"\"startup_output\": \"off\"", "\"startup_output\": \"future\""},
    };
    const auto json = encode(changed());
    for (const auto &c : cases) {
        const auto read = parse(replaced(json, c[0], c[1]));
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(33, read.brightness, c[1]);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(2, read.meterFunction, c[1]);
    }
    // The values that were unknown are the defaults.
    const auto read = parse(replaced(replaced(json, "\"face\": \"segment\"", "\"face\": \"future\""),
                                     "\"hold_ms\": 2000", "\"hold_ms\": 1234"));
    TEST_ASSERT_EQUAL_UINT32(Preferences{}.meter.face, read.meter.face);
    TEST_ASSERT_EQUAL_UINT32(Preferences{}.holdTime, read.holdTime);
}

// The 4-20 mA loop (GitHub #276) is written as mA DC, the input it reads, which builds before it have,
// and exactly under the *_exact keys they ignore: they read the file and open in mA DC.
void test_current_loop_is_written_for_older_builds() {
    const unsigned loop = unsigned(dmm::Function::CurrentLoop), milliamps = unsigned(dmm::Function::MilliampsDc);
    Preferences prefs = changed();
    prefs.meterFunction = loop;
    prefs.meter.rangeFunction = loop;
    const auto json = encode(prefs);
    TEST_ASSERT_TRUE(json.find("\"function\": \"milliamps_dc\"") != std::string::npos);
    TEST_ASSERT_TRUE(json.find("\"function_exact\": \"current_loop\"") != std::string::npos);
    TEST_ASSERT_TRUE(json.find("\"range_function\": \"milliamps_dc\"") != std::string::npos);
    TEST_ASSERT_TRUE(json.find("\"range_function_exact\": \"current_loop\"") != std::string::npos);
    const auto read = parse(json);
    assertKept(read);
    TEST_ASSERT_EQUAL_UINT32(loop, read.meterFunction);
    TEST_ASSERT_EQUAL_UINT32(loop, read.meter.rangeFunction);
    // Without the exact keys (what an older build takes from it): mA DC.
    const auto older = parse(replaced(replaced(json, "\"function_exact\": \"current_loop\"", "\"function_exact_\": 0"),
                                      "\"range_function_exact\": \"current_loop\"", "\"range_function_exact_\": 0"));
    TEST_ASSERT_EQUAL_UINT32(milliamps, older.meterFunction);
    TEST_ASSERT_EQUAL_UINT32(milliamps, older.meter.rangeFunction);
    // Other functions: the plain key alone, as before.
    const auto plain = encode(changed());
    TEST_ASSERT_TRUE(plain.find("_exact") == std::string::npos);
    // Files of the first prototypes ("function": "current_loop") still read.
    const auto proto = parse(replaced(encode(changed()), "\"function\": \"resistance\"", "\"function\": \"current_loop\""));
    TEST_ASSERT_EQUAL_UINT32(loop, proto.meterFunction);
}

void test_wrong_type_still_refuses_the_file() {
    Preferences prefs;
    const auto json = replaced(encode(changed()), "\"function\": \"resistance\"", "\"function\": 7");
    TEST_ASSERT_FALSE(PreferencesJson::parse(json.data(), json.size(), prefs));
    const auto face = replaced(encode(changed()), "\"face\": \"segment\"", "\"face\": 2");
    TEST_ASSERT_FALSE(PreferencesJson::parse(face.data(), face.size(), prefs));
    const auto battery = replaced(encode(changed()), "\"battery\": \"icon\"", "\"battery\": 1");
    TEST_ASSERT_FALSE(PreferencesJson::parse(battery.data(), battery.size(), prefs));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_unknown_meter_function_keeps_the_file);
    RUN_TEST(test_unknown_range_function_keeps_the_file);
    RUN_TEST(test_unknown_choices_keep_the_file);
    RUN_TEST(test_current_loop_is_written_for_older_builds);
    RUN_TEST(test_wrong_type_still_refuses_the_file);
    return UNITY_END();
}
