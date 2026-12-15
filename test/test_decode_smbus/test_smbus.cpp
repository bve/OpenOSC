// SMBus on the I2C decoder (src/decode/protocols/i2c.cpp): the PEC's CRC-8 (x^8 + x^2 + x + 1).
#include "openosc/decode/protocols/i2c.hpp"
#include <unity.h>

using namespace openosc::decoding::protocols;

void setUp() {}
void tearDown() {}

void test_crc8_is_the_smbus_pec() {
    uint8_t crc = 0;
    for (const char *c = "123456789"; *c; ++c) crc = I2cDecoder::crc8(crc, uint8_t(*c));
    TEST_ASSERT_EQUAL_HEX8(0xF4, crc); // CRC-8/SMBUS check value.
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_crc8_is_the_smbus_pec);
    return UNITY_END();
}
