// SMBus on the I2C decoder (src/decode/protocols/i2c.cpp, I2cOptions::smbus) and its Detail text
// (src/decode/table_text.cpp): the PEC's CRC-8 (x^8 + x^2 + x + 1), tTIMEOUT, and the message names. Synthetic SDA (CH1) and SCL (CH2) as test_decode_i2c: 20
// points a bit, SDA changing 5 points into SCL low.
#include "openosc/decode/protocols/i2c.hpp"
#include "openosc/decode/settings.hpp"
#include "openosc/decode/table_text.hpp"
#include <unity.h>
#include <cstring>
#include <initializer_list>
#include <vector>

using namespace openosc::decoding;
using namespace openosc::decoding::protocols;

namespace {
ResultSet result;

struct Bus {
    std::vector<Transition> edges;
    uint32_t t = 100;
    int sda = 1, scl = 1;
    uint8_t pec = 0; // The PEC of what was sent since the last START.
    void set(uint8_t channel, int level, uint32_t at) {
        int &line = channel == 0 ? sda : scl;
        if (line == level) return;
        line = level;
        edges.push_back({at, uint8_t(level), channel});
    }
    void start() { set(0, 0, t); set(1, 0, t + 10); t += 10; pec = 0; }
    void repeatedStart() { set(0, 1, t + 5); set(1, 1, t + 10); set(0, 0, t + 15); set(1, 0, t + 20); t += 20; }
    void bit(int b) { set(0, b, t + 5); set(1, 1, t + 10); set(1, 0, t + 20); t += 20; }
    void byte(uint8_t value, int ack = 0) {
        for (int i = 7; i >= 0; --i) bit((value >> i) & 1);
        bit(ack);
        pec = I2cDecoder::crc8(pec, value);
    }
    void bytes(std::initializer_list<uint8_t> values) { for (uint8_t v : values) byte(v); }
    void stop() { set(0, 0, t + 5); set(1, 1, t + 10); set(0, 1, t + 20); t += 40; }
};

void decode(const Bus &bus, bool smbus = true, uint32_t timeoutPoints = 0) {
    I2cDecoder decoder;
    I2cOptions o;
    o.smbus = smbus; o.timeoutPoints = timeoutPoints;
    TEST_ASSERT_TRUE(decoder.configure(o));
    result.reset(RecordKey{}, 0, smbus ? Protocol::Smbus : Protocol::I2c);
    decoder.start(result, 1);
    decoder.initialLevel(1, 1);
    decoder.feed(bus.edges.data(), unsigned(bus.edges.size()), result);
    decoder.finish(bus.t + 100, result);
}
// Detail's SMBus line (the third protocol line) of event `index`.
const char *message(unsigned index) {
    static TableText::Line line;
    Settings s;
    s.protocol = Protocol::Smbus;
    TEST_ASSERT_TRUE(TableText::detail(result, index, s, 7, line));
    return line;
}
void contains(const char *expected, const char *text) {
    if (!std::strstr(text, expected)) TEST_FAIL_MESSAGE(text);
}
} // namespace

void setUp() {}
void tearDown() {}

void test_crc8_is_the_smbus_pec() {
    uint8_t crc = 0;
    for (const char *c = "123456789"; *c; ++c) crc = I2cDecoder::crc8(crc, uint8_t(*c));
    TEST_ASSERT_EQUAL_HEX8(0xF4, crc); // CRC-8/SMBUS check value.
}

void test_plain_i2c_is_unchanged() {
    Bus bus;
    bus.start(); bus.bytes({0x16 << 1, 0x3C, 0x55}); bus.stop();
    decode(bus, false);
    TEST_ASSERT_EQUAL_HEX16(0, result.event(0).flags & (ErrorFlags | NotChecked));
}

void test_block_read_by_its_byte_count() {
    Bus bus;
    bus.start(); bus.bytes({0x0B << 1, 0x20});
    bus.repeatedStart(); bus.byte((0x0B << 1) | 1);
    bus.bytes({3, 'a', 'b'}); bus.byte('c', 1); bus.stop();
    decode(bus);
    contains("Block Read cmd 20 3 B", message(1));
}

void test_send_and_receive_byte_and_quick_command() {
    Bus bus;
    bus.start(); bus.byte(0x48 << 1); bus.byte(0xA5); bus.stop();       // Send Byte.
    bus.start(); bus.byte((0x48 << 1) | 1); bus.byte(0x5A, 1); bus.stop(); // Receive Byte.
    bus.start(); bus.byte(0x48 << 1); bus.stop();                        // Quick Command.
    decode(bus);
    TEST_ASSERT_EQUAL_UINT(3, result.count());
    contains("Send Byte A5", message(0));
    contains("Receive Byte 5A", message(1));
    contains("Quick Command (write)", message(2));
}

void test_alert_response_names_the_device() {
    Bus bus;
    bus.start(); bus.byte((0x0C << 1) | 1); bus.byte(0x2C << 1, 1); bus.stop();
    decode(bus);
    contains("Alert Response from 2C", message(0));
}

void test_clock_held_low_past_ttimeout() {
    Bus bus;
    bus.start(); bus.byte(0x16 << 1); bus.t += 1000; bus.byte(0x3C); bus.stop(); // SCL low 1000+ points.
    decode(bus, true, 500);
    TEST_ASSERT_TRUE(result.event(0).flags & SyncError);
    TEST_ASSERT_EQUAL_STRING("TIM", TableText::code(result.event(0)));
    decode(bus, true, 2000); // Under tTIMEOUT: no flag.
    TEST_ASSERT_FALSE(result.event(0).flags & SyncError);
}

void test_protocol_entry() {
    TEST_ASSERT_EQUAL_STRING("SMBus", Protocols::name(Protocol::Smbus));
    TEST_ASSERT_EQUAL_STRING("smbus", Protocols::key(Protocol::Smbus));
    TEST_ASSERT_EQUAL_UINT(Protocols::family(Protocol::I2c), Protocols::family(Protocol::Smbus));
    Settings s;
    s.protocol = Protocol::Smbus; s.enabled = 1;
    TEST_ASSERT_TRUE(s.valid());
    TEST_ASSERT_EQUAL_UINT(3, s.sources());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_crc8_is_the_smbus_pec);
    RUN_TEST(test_plain_i2c_is_unchanged);
    RUN_TEST(test_block_read_by_its_byte_count);
    RUN_TEST(test_send_and_receive_byte_and_quick_command);
    RUN_TEST(test_alert_response_names_the_device);
    RUN_TEST(test_clock_held_low_past_ttimeout);
    RUN_TEST(test_protocol_entry);
    return UNITY_END();
}
