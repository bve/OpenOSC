#include "openosc/data/decimal.hpp"
#include <cstring>
#include <unity.h>

using openosc::Decimal;

void setUp() {}
void tearDown() {}

void test_integer_preserves_all_digits_at_word_boundaries() {
    const auto check = [](uint64_t value, const char *expected) {
        char text[21];
        const size_t n = std::strlen(expected);
        TEST_ASSERT_EQUAL_UINT(n, Decimal::integer(value, text, n + 1));
        TEST_ASSERT_EQUAL_STRING(expected, text);
    };
    check(0, "0");
    check(1000000000, "1000000000");
    check(UINT32_MAX, "4294967295");
    check(uint64_t(UINT32_MAX) + 1, "4294967296");
    check(10000000000000000001ULL, "10000000000000000001");
    check(UINT64_MAX, "18446744073709551615");
}

void test_integer_leaves_a_short_buffer_untouched() {
    char text[10] = "unchanged";
    TEST_ASSERT_EQUAL_UINT(0, Decimal::integer(UINT32_MAX, text, sizeof text));
    TEST_ASSERT_EQUAL_STRING("unchanged", text);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_integer_preserves_all_digits_at_word_boundaries);
    RUN_TEST(test_integer_leaves_a_short_buffer_untouched);
    return UNITY_END();
}
