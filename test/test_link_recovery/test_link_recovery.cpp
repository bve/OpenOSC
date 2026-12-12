#include "openosc/companion/link_recovery.hpp"
#include <unity.h>

using namespace openosc::companion;

void setUp() {}
void tearDown() {}

void test_an_expired_status_restarts_the_link() {
    LinkRecovery recovery;
    TEST_ASSERT_TRUE(recovery.expired(Command::Status, 1000));
    TEST_ASSERT_TRUE(recovery.restarting());
}

void test_an_expired_file_transfer_restarts_the_link() {
    // Before, it ended the link until the Wireless Module menu started it again.
    LinkRecovery recovery;
    TEST_ASSERT_TRUE(recovery.expired(Command::FileExchange, 1000));
    TEST_ASSERT_TRUE(recovery.restarting());
}

void test_an_expired_module_update_poll_restarts_the_link() {
    LinkRecovery recovery;
    TEST_ASSERT_TRUE(recovery.expired(Command::ModuleUpdate, 1000));
}

void test_other_commands_end_the_link_as_before() {
    LinkRecovery recovery;
    TEST_ASSERT_FALSE(recovery.expired(Command::Scan, 1000));
    TEST_ASSERT_FALSE(recovery.restarting());
}

void test_the_restarts_run_out() {
    LinkRecovery recovery;
    uint32_t now = 1000;
    for (unsigned i = 0; i < LinkRecovery::Attempts; ++i) TEST_ASSERT_TRUE(recovery.expired(Command::FileExchange, now += 100));
    TEST_ASSERT_FALSE(recovery.expired(Command::FileExchange, now += 100));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_an_expired_status_restarts_the_link);
    RUN_TEST(test_an_expired_file_transfer_restarts_the_link);
    RUN_TEST(test_an_expired_module_update_poll_restarts_the_link);
    RUN_TEST(test_other_commands_end_the_link_as_before);
    RUN_TEST(test_the_restarts_run_out);
    return UNITY_END();
}
