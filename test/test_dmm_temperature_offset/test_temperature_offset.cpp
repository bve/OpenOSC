// DMM temperature reading offset (GitHub #608): thermocouple and meter-native temperature paths,
// Fahrenheit display scaling, peer REL exclusion, and reset on offset change.
#include "openosc/data/csv.hpp"
#include "openosc/data/session_log.hpp"
#include "openosc/measurement/dmm/packet.hpp"
#include "openosc/measurement/dmm/session.hpp"
#include <cstdlib>
#include <cstring>
#include <string>
#include <unity.h>

using namespace openosc;
using namespace openosc::dmm;

namespace {
struct Synthetic {
    uint8_t bytes[Packet::Bytes]{0xff};
    void seal() { bytes[17] = Packet::checksum(bytes); }
};

// "0.000" mV DC, auto range: 0 0 0 0 = 0xeb, point on p[2].
Synthetic zeroMillivoltsDc() {
    Synthetic s;
    auto *p = s.bytes + 1;
    p[4] = 0x00;
    p[3] = 0xeb;
    p[2] = 0xeb | 0x10;
    p[1] = 0xeb;
    p[0] = 0xeb;
    p[10] = 0x10 | 0x04; // DC, AUTO.
    p[15] = 0x08 | 0x02; // mV.
    s.seal();
    return s;
}

// "25.0" degC meter-native temperature packet (rawUnit "x" -> Quantity::Temperature, degC).
Synthetic nativeTemperature25C(bool peerRelative) {
    Synthetic s;
    auto *p = s.bytes + 1;
    p[4] = 0x00;
    p[3] = 0x00;
    p[2] = 0xad;        // '2'
    p[1] = 0xc7;        // '5'
    p[0] = 0xeb | 0x10; // ".0"
    p[9] = peerRelative ? 0x20 : 0x00;
    p[14] = 0x10;       // 'x' (degC)
    s.seal();
    return s;
}
// The CSV line's column `index` (from 0) as a number.
double column(const char *line, unsigned index) {
    for (unsigned i = 0; i < index && line; ++i) {
        line = std::strchr(line, ',');
        if (line) ++line;
    }
    return line ? std::strtod(line, nullptr) : -1e9;
}
} // namespace

void setUp() {}
void tearDown() {}

void test_thermocouple_reading_applies_offset() {
    const auto mv = zeroMillivoltsDc();
    Session session;
    TemperatureSettings settings{250, false, JunctionSource::Manual, ThermocoupleType::K, 0};
    session.configureTemperature(settings, 1000);
    session.thermocouple(true, 1000);

    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 2000));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 25.0, session.displayed().primary.si);
    TEST_ASSERT_EQUAL_STRING("25.0", session.displayed().mainText);
    TEST_ASSERT_EQUAL_STRING("degC", session.displayed().unit);

    settings.offsetDeciC = 20; // +2.0 degC.
    session.configureTemperature(settings, 3000);
    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 4000));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 27.0, session.displayed().primary.si);
    TEST_ASSERT_EQUAL_STRING("27.0", session.displayed().mainText);

    settings.offsetDeciC = -15; // -1.5 degC.
    session.configureTemperature(settings, 5000);
    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 6000));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 23.5, session.displayed().primary.si);
    TEST_ASSERT_EQUAL_STRING("23.5", session.displayed().mainText);
}

void test_fahrenheit_scales_offset_by_1_8() {
    const auto mv = zeroMillivoltsDc();
    Session session;
    // 25.0 degC + 2.0 degC = 27.0 degC = 80.6 degF (77.0 + 3.6 degF).
    TemperatureSettings settings{250, true, JunctionSource::Manual, ThermocoupleType::K, 20};
    session.configureTemperature(settings, 1000);
    session.thermocouple(true, 1000);

    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 2000));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 27.0, session.displayed().primary.si);
    TEST_ASSERT_EQUAL_STRING("80.6", session.displayed().mainText);
    TEST_ASSERT_EQUAL_STRING("degF", session.displayed().unit);
}

void test_meter_temperature_applies_offset_and_skips_peer_relative() {
    Session session;
    TemperatureSettings settings{250, false, JunctionSource::Manual, ThermocoupleType::K, -25}; // -2.5 degC.
    session.configureTemperature(settings, 1000);

    const auto absolute = nativeTemperature25C(false);
    TEST_ASSERT_TRUE(session.accept(absolute.bytes, Packet::Bytes, 2000));
    TEST_ASSERT_FALSE(session.displayed().peerRelative);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 22.5, session.displayed().primary.si);
    TEST_ASSERT_EQUAL_STRING("22.5", session.displayed().mainText);

    // Peer REL reports a temperature difference, so the absolute reading offset must not apply.
    const auto delta = nativeTemperature25C(true);
    TEST_ASSERT_TRUE(session.accept(delta.bytes, Packet::Bytes, 3000));
    TEST_ASSERT_TRUE(session.displayed().peerRelative);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 25.0, session.displayed().primary.si);
    TEST_ASSERT_EQUAL_STRING("25.0", session.displayed().mainText);
}

void test_offset_change_resets_temperature_reading() {
    const auto mv = zeroMillivoltsDc();
    Session session;
    TemperatureSettings settings{250, false, JunctionSource::Manual, ThermocoupleType::K, 0};
    session.configureTemperature(settings, 1000);
    session.thermocouple(true, 1000);
    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 2000));
    TEST_ASSERT_TRUE(session.hold(true));
    TEST_ASSERT_TRUE(session.held());
    TEST_ASSERT_EQUAL(DataStatus::Ok, session.displayed().primary.status);

    settings.offsetDeciC = 10;
    session.configureTemperature(settings, 3000);
    TEST_ASSERT_FALSE(session.held());
    TEST_ASSERT_EQUAL(DataStatus::NoData, session.displayed().primary.status);
}

void test_offset_range_and_validity() {
    TEST_ASSERT_TRUE(TemperatureSettings::offsetInRange(-100));
    TEST_ASSERT_TRUE(TemperatureSettings::offsetInRange(0));
    TEST_ASSERT_TRUE(TemperatureSettings::offsetInRange(100));
    TEST_ASSERT_FALSE(TemperatureSettings::offsetInRange(-101));
    TEST_ASSERT_FALSE(TemperatureSettings::offsetInRange(101));
    TemperatureSettings settings;
    settings.offsetDeciC = 100;
    TEST_ASSERT_TRUE(settings.valid());
    settings.offsetDeciC = -100;
    TEST_ASSERT_TRUE(settings.valid());
    settings.offsetDeciC = 101;
    TEST_ASSERT_FALSE(settings.valid());
    settings.offsetDeciC = -101;
    TEST_ASSERT_FALSE(settings.valid());
}

// The per-packet CSV keeps the reading without the offset and the offset beside value_si (GitHub #608).
void test_csv_temperature_columns() {
    const auto mv = zeroMillivoltsDc();
    Session session;
    TemperatureSettings settings{250, false, JunctionSource::Manual, ThermocoupleType::K, 20}; // +2.0 degC.
    session.configureTemperature(settings, 1000);
    session.thermocouple(true, 1000);
    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 2000));
    char line[360];
    TEST_ASSERT_GREATER_THAN_UINT(0, Csv::dmm(session.displayed(), false, line, sizeof line, nullptr, &settings));
    TEST_ASSERT_NOT_EQUAL_MESSAGE(std::string::npos, std::string(line).find(",2.0\r\n"), line);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 27.0, column(line, 4));  // value_si: with the offset.
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 25.0, column(line, 14)); // temp_raw_si: without it.

    settings.offsetDeciC = -5; // -0.5 degC.
    session.configureTemperature(settings, 3000);
    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 4000));
    TEST_ASSERT_GREATER_THAN_UINT(0, Csv::dmm(session.displayed(), false, line, sizeof line, nullptr, &settings));
    TEST_ASSERT_NOT_EQUAL_MESSAGE(std::string::npos, std::string(line).find(",-0.5\r\n"), line);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 24.5, column(line, 4));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 25.0, column(line, 14));

    // Without the settings, or under the meter's own REL (a difference): the columns stay empty.
    TEST_ASSERT_GREATER_THAN_UINT(0, Csv::dmm(session.displayed(), false, line, sizeof line));
    TEST_ASSERT_NOT_EQUAL_MESSAGE(std::string::npos, std::string(line).find(",,,,,,\r\n"), line);
    Session meter;
    meter.configureTemperature(settings, 1000);
    const auto delta = nativeTemperature25C(true);
    TEST_ASSERT_TRUE(meter.accept(delta.bytes, Packet::Bytes, 2000));
    TEST_ASSERT_GREATER_THAN_UINT(0, Csv::dmm(meter.displayed(), false, line, sizeof line, nullptr, &settings));
    TEST_ASSERT_NOT_EQUAL_MESSAGE(std::string::npos, std::string(line).find(",,,,,,\r\n"), line);
}

// A temperature session records its offset in the header, and a reading with another offset is another
// measurement, as with another thermocouple type.
void test_session_log_records_offset() {
    const auto mv = zeroMillivoltsDc();
    Session session;
    TemperatureSettings settings{250, false, JunctionSource::Manual, ThermocoupleType::J, -15}; // -1.5 degC.
    session.configureTemperature(settings, 1000);
    session.thermocouple(true, 1000);
    TEST_ASSERT_TRUE(session.accept(mv.bytes, Packet::Bytes, 2000));
    const Result &reading = session.displayed();

    LogContext context;
    TEST_ASSERT_TRUE(LogContext::of(reading, Function::Temperature, context, ThermocoupleType::J, -15));
    char header[2 * SessionCsv::LineBytes];
    TEST_ASSERT_GREATER_THAN_UINT(0, SessionCsv::metadata(LogSettings{}, context, "ZT703S", header, sizeof header));
    TEST_ASSERT_NOT_EQUAL_MESSAGE(std::string::npos, std::string(header).find(",thermocouple=J,temp_offset_c=-1.5\r\n"), header);

    TEST_ASSERT_EQUAL(LogStatus::Ok, context.classify(reading, Function::Temperature, ThermocoupleType::J, -15));
    TEST_ASSERT_EQUAL(LogStatus::OtherFunction, context.classify(reading, Function::Temperature, ThermocoupleType::J, 0));

    // The header reads back; a file without the key (an earlier firmware) has no offset.
    SessionInfo info;
    LogRecord record;
    const char *function = std::strstr(header, "# function=");
    TEST_ASSERT_NOT_NULL(function);
    const size_t length = size_t(std::strstr(function, "\r\n") - function);
    TEST_ASSERT_EQUAL(SessionParser::Line::Comment, SessionParser::parse(function, length, info, record));
    TEST_ASSERT_EQUAL_INT(-15, info.context.temperatureOffsetDeciC);
    TEST_ASSERT_EQUAL(ThermocoupleType::J, info.context.thermocouple);
    SessionInfo old;
    const char legacy[] = "# function=temperature_k,quantity=temperature,unit=degC,dmm_relative=0,board=ZT703S";
    TEST_ASSERT_EQUAL(SessionParser::Line::Comment, SessionParser::parse(legacy, sizeof legacy - 1, old, record));
    TEST_ASSERT_EQUAL_INT(0, old.context.temperatureOffsetDeciC);

    // The meter's own REL records differences: no offset key, and another offset is the same measurement.
    Session meter;
    meter.configureTemperature(settings, 1000);
    const auto delta = nativeTemperature25C(true);
    TEST_ASSERT_TRUE(meter.accept(delta.bytes, Packet::Bytes, 2000));
    LogContext relative;
    TEST_ASSERT_TRUE(LogContext::of(meter.displayed(), Function::Temperature, relative, ThermocoupleType::Count, -15));
    TEST_ASSERT_GREATER_THAN_UINT(0, SessionCsv::metadata(LogSettings{}, relative, "ZT703S", header, sizeof header));
    TEST_ASSERT_EQUAL(std::string::npos, std::string(header).find("temp_offset_c"));
    TEST_ASSERT_EQUAL(LogStatus::Ok, relative.classify(meter.displayed(), Function::Temperature, ThermocoupleType::Count, 20));

    // Another function has no offset key.
    LogContext volts = context;
    volts.function = Function::VoltageDc;
    volts.quantity = Quantity::Voltage;
    TEST_ASSERT_GREATER_THAN_UINT(0, SessionCsv::metadata(LogSettings{}, volts, "ZT703S", header, sizeof header));
    TEST_ASSERT_EQUAL(std::string::npos, std::string(header).find("temp_offset_c"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_thermocouple_reading_applies_offset);
    RUN_TEST(test_fahrenheit_scales_offset_by_1_8);
    RUN_TEST(test_meter_temperature_applies_offset_and_skips_peer_relative);
    RUN_TEST(test_offset_change_resets_temperature_reading);
    RUN_TEST(test_offset_range_and_validity);
    RUN_TEST(test_csv_temperature_columns);
    RUN_TEST(test_session_log_records_offset);
    return UNITY_END();
}
