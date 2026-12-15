// SWD decoder (src/decode/protocols/swd.cpp) on synthetic SWCLK/SWDIO lines.
// SWD transmits every field least-significant bit first. The request has an even parity bit, ACK is
// three bits, and an ACK-OK transfer has a 32-bit data word followed by its even parity bit.
#include "openosc/decode/protocols/swd.hpp"
#include <unity.h>
#include <vector>

using namespace openosc;
using namespace openosc::decoding;
using namespace openosc::decoding::protocols;

namespace {
ResultSet result;

struct Bus {
    std::vector<Transition> edges;
    uint32_t t = 1000, half = 10;
    int clock = 0, data = 1;

    void set(uint8_t channel, int level, uint32_t at) {
        int &line = channel == 0 ? clock : data;
        if (line == level) return;
        line = level;
        edges.push_back({at, uint8_t(level), channel});
    }
    void bit(unsigned value) {
        set(1, int(value), t + 2);
        set(0, 1, t + half);
        set(0, 0, t + 2 * half);
        t += 2 * half;
    }
    void bits(uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i) bit((value >> i) & 1u);
    }
    void idle(unsigned count) { for (unsigned i = 0; i < count; ++i) bit(1); }
};

uint8_t request(bool ap, bool read, unsigned address) {
    uint8_t value = uint8_t(0x81u | (ap ? 2u : 0u) | (read ? 4u : 0u) | ((address / 4u) & 3u) << 3);
    unsigned parity = 0;
    for (unsigned bit = 1; bit <= 4; ++bit) parity ^= (value >> bit) & 1u;
    return uint8_t(value | parity << 5);
}
void transfer(Bus &bus, bool ap, bool read, unsigned address, unsigned ack, uint32_t data = 0) {
    bus.bits(request(ap, read, address), 8);
    bus.bit(1); // Turnaround after the host request.
    bus.bits(ack, 3);
    if (ack != SwdDecoder::AckOk) return;
    if (!read) bus.bit(1); // Turnaround before the host write data.
    bus.bits(data, 32);
    unsigned parity = 0;
    for (unsigned i = 0; i < 32; ++i) parity ^= (data >> i) & 1u;
    bus.bit(parity);
    bus.bit(1); // Turnaround before the next request.
}
void decode(const Bus &bus) {
    SwdDecoder decoder;
    SwdOptions options;
    TEST_ASSERT_TRUE(decoder.configure(options));
    result.reset(RecordKey{}, 0, Protocol::Swd);
    result.samplesPerSecond = Rational{100000000, 1};
    decoder.start(result, 0);
    decoder.initialLevel(1, 1);
    decoder.feed(bus.edges.data(), unsigned(bus.edges.size()), result);
    decoder.finish(bus.t + 100, result);
}
} // namespace

void setUp() {}
void tearDown() {}

void test_read_ok_is_decoded_lsb_first() {
    Bus bus;
    bus.idle(8);
    transfer(bus, true, true, 0x0C, SwdDecoder::AckOk, 0xA5C3F00D);
    decode(bus);
    TEST_ASSERT_EQUAL_UINT(1, result.count());
    const auto &event = result.event(0);
    TEST_ASSERT_EQUAL_HEX8(SwdFrame, event.kind);
    TEST_ASSERT_TRUE(SwdDecoder::apnDP(event));
    TEST_ASSERT_TRUE(SwdDecoder::read(event));
    TEST_ASSERT_EQUAL_UINT(0x0C, SwdDecoder::address(event));
    TEST_ASSERT_EQUAL_UINT(SwdDecoder::AckOk, SwdDecoder::ack(event));
    TEST_ASSERT_EQUAL_UINT(44, SwdDecoder::bits(event));
    TEST_ASSERT_EQUAL_UINT8(2, event.count);
    const auto *payload = result.pool(event.payload);
    TEST_ASSERT_EQUAL_HEX16(0xF00D, uint16_t(payload[0] | payload[1] << 8));
    TEST_ASSERT_EQUAL_HEX16(0xA5C3, uint16_t(payload[2] | payload[3] << 8));
    TEST_ASSERT_BITS_LOW(uint16_t(ErrorFlags | Ambiguous | FsLow | DecodeEvent::Cut), event.flags);
}

void test_write_ok_is_decoded_without_data_direction_assumption() {
    Bus bus;
    bus.idle(8);
    transfer(bus, false, false, 0x04, SwdDecoder::AckOk, 0x12345678);
    decode(bus);
    TEST_ASSERT_EQUAL_UINT(1, result.count());
    const auto &event = result.event(0);
    TEST_ASSERT_FALSE(SwdDecoder::apnDP(event));
    TEST_ASSERT_FALSE(SwdDecoder::read(event));
    TEST_ASSERT_EQUAL_UINT(0x04, SwdDecoder::address(event));
    TEST_ASSERT_EQUAL_UINT(44, SwdDecoder::bits(event));
    TEST_ASSERT_EQUAL_HEX16(0x5678, uint16_t(result.pool(event.payload)[0] | result.pool(event.payload)[1] << 8));
    TEST_ASSERT_BITS_LOW(ErrorFlags, event.flags);
}

void test_wait_and_fault_have_no_data_payload() {
    for (unsigned ack : {unsigned(SwdDecoder::AckWait), unsigned(SwdDecoder::AckFault), unsigned(SwdDecoder::AckProtocol)}) {
        Bus bus;
        bus.idle(8);
        transfer(bus, false, true, 0x00, ack);
        decode(bus);
        TEST_ASSERT_EQUAL_UINT(1, result.count());
        TEST_ASSERT_EQUAL_UINT(ack, SwdDecoder::ack(result.event(0)));
        TEST_ASSERT_EQUAL_UINT(11, SwdDecoder::bits(result.event(0)));
        TEST_ASSERT_EQUAL_UINT8(0, result.event(0).count);
        TEST_ASSERT_BITS_HIGH(NoAck, result.event(0).flags);
    }
}

void test_back_to_back_transfers_resynchronise_after_turnaround() {
    Bus bus;
    bus.idle(8);
    transfer(bus, true, true, 0x00, SwdDecoder::AckOk, 0x11223344);
    transfer(bus, false, false, 0x0C, SwdDecoder::AckOk, 0x55667788);
    decode(bus);
    TEST_ASSERT_EQUAL_UINT(2, result.count());
    TEST_ASSERT_EQUAL_UINT(0x00, SwdDecoder::address(result.event(0)));
    TEST_ASSERT_EQUAL_UINT(0x0C, SwdDecoder::address(result.event(1)));
    TEST_ASSERT_TRUE(SwdDecoder::read(result.event(0)));
    TEST_ASSERT_FALSE(SwdDecoder::read(result.event(1)));
}

void test_cut_request_is_not_reported_as_a_complete_frame() {
    Bus bus;
    bus.idle(8);
    bus.bits(request(true, true, 0x00), 5); // Ends inside the request.
    decode(bus);
    TEST_ASSERT_EQUAL_UINT(0, result.count());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_read_ok_is_decoded_lsb_first);
    RUN_TEST(test_write_ok_is_decoded_without_data_direction_assumption);
    RUN_TEST(test_wait_and_fault_have_no_data_payload);
    RUN_TEST(test_back_to_back_transfers_resynchronise_after_turnaround);
    RUN_TEST(test_cut_request_is_not_reported_as_a_complete_frame);
    return UNITY_END();
}
