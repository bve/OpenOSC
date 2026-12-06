// DMM continuity Beep + Flash (dmm::Continuity::closed): which readings flash the DMM body, without hardware.
#include "openosc/measurement/dmm/continuity.hpp"
#include <unity.h>

using namespace openosc;
using namespace openosc::dmm;

void setUp() {}
void tearDown() {}

namespace {
Result reading(Kind kind, double ohms, DataStatus status = DataStatus::Ok, Quantity quantity = Quantity::Resistance) {
    Result r;
    r.kind = kind;
    r.primary.si = ohms;
    r.primary.quantity = quantity;
    r.primary.status = status;
    return r;
}
} // namespace

void test_closed_below_threshold() {
    TEST_ASSERT_TRUE(Continuity::closed(reading(Kind::Continuity, 0)));
    TEST_ASSERT_TRUE(Continuity::closed(reading(Kind::Continuity, 0.4)));
    TEST_ASSERT_TRUE(Continuity::closed(reading(Kind::Continuity, Continuity::FlashOhms - 0.1)));
}

void test_open_at_or_above_threshold() {
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Continuity, Continuity::FlashOhms)));
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Continuity, 420)));
}

// OL, no reading or an unreadable packet: the circuit is open, never a flash.
void test_open_without_a_value() {
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Continuity, 0, DataStatus::Overload)));
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Continuity, 0, DataStatus::NoReading)));
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Continuity, 0, DataStatus::Unsupported)));
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Continuity, 0, DataStatus::Ok, Quantity::Unknown)));
}

// Only the continuity function: a low resistance or a diode with the beeper flag does not flash.
void test_only_continuity_function() {
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Resistance, 1)));
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::DiodeWithBeeper, 0.1, DataStatus::Ok, Quantity::Voltage)));
    TEST_ASSERT_FALSE(Continuity::closed(reading(Kind::Dc, 0.1, DataStatus::Ok, Quantity::Voltage)));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_closed_below_threshold);
    RUN_TEST(test_open_at_or_above_threshold);
    RUN_TEST(test_open_without_a_value);
    RUN_TEST(test_only_continuity_function);
    return UNITY_END();
}
