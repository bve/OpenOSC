// RTD temperature readings in the DMM session (GitHub #641): with a Pt sensor chosen, Temperature
// converts the meter's resistance packets (IEC 60751) after taking the leads' resistance off.
// - Pt100 in ohm and Pt1000 in kOhm convert; degF scales;
// - the lead resistance is subtracted, and a change of it restarts the reading;
// - OL (open probe) and a resistance beyond the curve are overloads, and the readings while AUTO
//   settles after OL are skipped as for resistance; the meter's own REL and a
//   millivolt packet (the probe's function not reached yet) give no reading;
// - an RTD needs no cold junction (configured with none set), and shows no junction window.
#include "openosc/measurement/dmm/function.hpp"
#include "openosc/measurement/dmm/packet.hpp"
#include "openosc/measurement/dmm/session.hpp"
#include <cstring>
#include <unity.h>

using namespace openosc;
using namespace openosc::dmm;

namespace {
struct Synthetic {
    uint8_t bytes[Packet::Bytes]{0xff};
    void seal() { bytes[17] = Packet::checksum(bytes); }
};

uint8_t segment(char c) {
    switch (c) {
    case '0': return 0xeb; case '1': return 0x0a; case '2': return 0xad; case '3': return 0x8f; case '4': return 0x4e;
    case '5': return 0xc7; case '6': return 0xe7; case '7': return 0x8a; case '8': return 0xef; case '9': return 0xcf;
    case 'L': return 0x61; default: return 0;
    }
}
// A resistance packet showing `text` (five positions, at most one point), AUTO, in ohm or kOhm.
Synthetic resistance(const char *text, bool kilo = false, bool peerRelative = false) {
    Synthetic s;
    auto *p = s.bytes + 1;
    for (unsigned i = 0; i < 5; ++i) p[i] = 0;
    unsigned position = 4;
    for (const char *c = text; *c; ++c) {
        if (*c == '.') { p[position] |= 0x10; continue; } // The point before the next position.
        p[position] |= segment(*c);
        if (c[1] && c[1] != '.') --position;
        else if (c[1] == '.') --position;
    }
    p[9] = peerRelative ? 0x20 : 0x00;
    p[10] = 0x04; // AUTO.
    p[14] = 0x00;
    p[15] = 0x40 | (kilo ? 0x20 : 0x00); // Ohm (K: kOhm).
    s.seal();
    return s;
}
// "0.000" mV DC, auto range.
Synthetic zeroMillivoltsDc() {
    Synthetic s;
    auto *p = s.bytes + 1;
    p[4] = 0x00; p[3] = 0xeb; p[2] = 0xeb | 0x10; p[1] = 0xeb; p[0] = 0xeb;
    p[10] = 0x10 | 0x04; // DC, AUTO.
    p[15] = 0x08 | 0x02; // mV.
    s.seal();
    return s;
}
TemperatureSettings rtd(TemperatureSensor sensor, uint8_t leadCentiOhms = 0, bool fahrenheit = false) {
    TemperatureSettings settings;
    settings.junctionDeciC = TemperatureSettings::Unset; // An RTD needs none.
    settings.fahrenheit = fahrenheit;
    settings.sensor = sensor;
    settings.leadCentiOhms = leadCentiOhms;
    return settings;
}
// A session reading Temperature through `settings`.
void start(Session &session, const TemperatureSettings &settings) {
    session.configureTemperature(settings, 1000);
    session.thermocouple(true, 1000);
    TEST_ASSERT_TRUE(session.thermocouple());
}
uint64_t at = 2000;
const Result &read(Session &session, const Synthetic &packet) {
    TEST_ASSERT_TRUE(session.accept(packet.bytes, Packet::Bytes, at += 1000));
    return session.displayed();
}
} // namespace

void setUp() {}
void tearDown() {}

void test_packets_decode_as_resistance() {
    Result result;
    const auto ohms = resistance("138.51");
    TEST_ASSERT_TRUE(Decoder::decode(ohms.bytes, Packet::Bytes, result));
    TEST_ASSERT_EQUAL_STRING("138.51", result.mainText);
    TEST_ASSERT_EQUAL_STRING("Ohm", result.unit);
    TEST_ASSERT_EQUAL(int(Function::Resistance), int(Functions::identify(result)));
    const auto kilo = resistance("1.3851", true);
    TEST_ASSERT_TRUE(Decoder::decode(kilo.bytes, Packet::Bytes, result));
    TEST_ASSERT_EQUAL_STRING("kOhm", result.unit);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, 1385.1, result.primary.si);
}

void test_pt100_and_pt1000_convert() {
    Session pt100;
    start(pt100, rtd(TemperatureSensor::Pt100));
    auto shown = read(pt100, resistance("138.51"));
    TEST_ASSERT_EQUAL(int(DataStatus::Ok), int(shown.primary.status));
    TEST_ASSERT_EQUAL(int(Quantity::Temperature), int(shown.primary.quantity));
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 100.0, shown.primary.si);
    TEST_ASSERT_EQUAL_STRING("100.0", shown.mainText);
    TEST_ASSERT_EQUAL_STRING("degC", shown.unit);
    shown = read(pt100, resistance("80.31"));
    TEST_ASSERT_EQUAL_STRING("-50.0", shown.mainText);
    TEST_ASSERT_EQUAL(int(Function::Temperature), int(pt100.functionOf(shown)));

    Session pt1000;
    start(pt1000, rtd(TemperatureSensor::Pt1000, 0, true));
    shown = read(pt1000, resistance("1.3851", true));
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 100.0, shown.primary.si);
    TEST_ASSERT_EQUAL_STRING("212.0", shown.mainText);
    TEST_ASSERT_EQUAL_STRING("degF", shown.unit);
}

void test_lead_resistance_is_subtracted() {
    Session session;
    auto settings = rtd(TemperatureSensor::Pt100, 35); // 0.35 ohm of leads.
    start(session, settings);
    auto shown = read(session, resistance("138.86"));
    TEST_ASSERT_EQUAL_STRING("100.0", shown.mainText);
    settings.leadCentiOhms = 0; // A change starts the reading again, as another junction does.
    session.configureTemperature(settings, at += 1000);
    TEST_ASSERT_EQUAL(int(DataStatus::NoData), int(session.displayed().primary.status));
    shown = read(session, resistance("138.86"));
    TEST_ASSERT_EQUAL_STRING("100.9", shown.mainText);
}

void test_open_probe_and_out_of_range_are_overloads() {
    for (const char *text : {" 0.L", "10.00", "400.00"}) { // Open; below -200 degC (a short); above 850 degC.
        Session session;
        start(session, rtd(TemperatureSensor::Pt100));
        const auto shown = read(session, resistance(text));
        TEST_ASSERT_EQUAL(int(DataStatus::Overload), int(shown.primary.status));
    }
}

// After OL the meter's AUTO hunts: its settling packets are skipped as for resistance itself.
void test_settling_after_open_probe() {
    Session session;
    start(session, rtd(TemperatureSensor::Pt100));
    read(session, resistance(" 0.L"));
    auto shown = read(session, resistance("1.3851", true)); // Another range on the way down: skipped.
    TEST_ASSERT_EQUAL(int(DataStatus::Overload), int(shown.primary.status));
    shown = read(session, resistance("138.51"));
    shown = read(session, resistance("138.51"));
    TEST_ASSERT_EQUAL_STRING("100.0", shown.mainText);
}

void test_meter_rel_and_other_functions_give_no_reading() {
    Session session;
    start(session, rtd(TemperatureSensor::Pt100));
    auto shown = read(session, resistance("138.51", false, true));
    TEST_ASSERT_EQUAL(int(DataStatus::NoReading), int(shown.primary.status));
    TEST_ASSERT_FALSE(shown.peerRelative);
    TEST_ASSERT_EQUAL_STRING("--", shown.mainText);
    shown = read(session, zeroMillivoltsDc()); // Still on mV: the switch to resistance is under way.
    TEST_ASSERT_EQUAL(int(DataStatus::NoReading), int(shown.primary.status));
    TEST_ASSERT_EQUAL_STRING("--", shown.mainText);
}

void test_rtd_needs_no_cold_junction() {
    auto settings = rtd(TemperatureSensor::Pt500);
    TEST_ASSERT_TRUE(settings.valid());
    TEST_ASSERT_FALSE(settings.manualConfigured());
    TEST_ASSERT_TRUE(settings.configured());
    settings.type = ThermocoupleType::B; // A junction outside B's window would be noted for a thermocouple.
    settings.junctionDeciC = -500;
    TEST_ASSERT_FALSE(settings.junctionOutsideWindow(std::nullopt));
    settings.sensor = TemperatureSensor::Thermocouple;
    TEST_ASSERT_TRUE(settings.junctionOutsideWindow(std::nullopt));
    settings.junctionDeciC = TemperatureSettings::Unset;
    TEST_ASSERT_FALSE(settings.configured());
    settings.sensor = TemperatureSensor::Count;
    TEST_ASSERT_FALSE(settings.valid());
}

void test_thermocouple_unchanged() {
    Session session;
    TemperatureSettings settings; // Thermocouple K, 25.0 degC manual junction.
    start(session, settings);
    auto shown = read(session, zeroMillivoltsDc());
    TEST_ASSERT_EQUAL_STRING("25.0", shown.mainText);
    shown = read(session, resistance("138.51")); // A thermocouple reads mV only.
    TEST_ASSERT_EQUAL(int(DataStatus::NoReading), int(shown.primary.status));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_packets_decode_as_resistance);
    RUN_TEST(test_pt100_and_pt1000_convert);
    RUN_TEST(test_lead_resistance_is_subtracted);
    RUN_TEST(test_open_probe_and_out_of_range_are_overloads);
    RUN_TEST(test_settling_after_open_probe);
    RUN_TEST(test_meter_rel_and_other_functions_give_no_reading);
    RUN_TEST(test_rtd_needs_no_cold_junction);
    RUN_TEST(test_thermocouple_unchanged);
    return UNITY_END();
}
