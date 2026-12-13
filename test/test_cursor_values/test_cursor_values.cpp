// The arithmetic behind the actual cursor values (include/openosc/ui/scope/cursor_values.hpp).
#include "openosc/ui/scope/cursor_values.hpp"
#include "openosc/ui/scope/viewport.hpp"
#include <initializer_list>
#include <unity.h>

using openosc::plot::CursorValues;
using openosc::plot::Options;
using openosc::plot::Viewport;
using openosc::scope::FrameMetadata;

void setUp() {}
void tearDown() {}

static void triggeredZeroIsTheCrossing() {
    const auto zero = CursorValues::zeroQ16(false, true, true, 1000, 400, 300, 0x4000);
    TEST_ASSERT_EQUAL_INT64(400LL * 65536 - 0x4000, zero);
    TEST_ASSERT_EQUAL_DOUBLE(0, CursorValues::seconds(zero, zero, 1e6));
    // 100 points after the crossing at 1 MS/s.
    TEST_ASSERT_DOUBLE_WITHIN(1e-12, 100e-6, CursorValues::seconds(zero + 100LL * 65536, zero, 1e6));
}
static void untriggeredUsesThePretrigger() {
    TEST_ASSERT_EQUAL_INT64(300LL * 65536, CursorValues::zeroQ16(false, false, true, 1000, 0, 300, 0));
    TEST_ASSERT_EQUAL_INT64(0, CursorValues::zeroQ16(false, false, false, 1000, 0, 300, 0));
}
static void rollZeroIsTheNewestPoint() {
    const auto zero = CursorValues::zeroQ16(true, true, true, 2001, 5, 5, 0);
    TEST_ASSERT_EQUAL_INT64(2000LL * 65536, zero);
    // The oldest point, 2000 points back at 1 kS/s: -2 s.
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, -2.0, CursorValues::seconds(0, zero, 1000));
    TEST_ASSERT_EQUAL_DOUBLE(0, CursorValues::seconds(zero, zero, 1000));
    TEST_ASSERT_EQUAL_INT64(0, CursorValues::zeroQ16(true, false, false, 0, 0, 0, 0));
    // With rollGrid sub-column shift, the right edge (samples - 1 + rollShiftQ16) reads 0 s.
    const int64_t shifted = CursorValues::zeroQ16(true, false, false, 2001, 0, 0, 0, 12345);
    TEST_ASSERT_EQUAL_DOUBLE(0, CursorValues::seconds(2000LL * 65536 + 12345, shifted, 1000));
}
static void levelsAreScaledByTheProbe() {
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 1.0, CursorValues::volts(30, 10, 0.05, 1, 1));
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 10.0, CursorValues::volts(30, 10, 0.05, 10, 1));
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, -1.0, CursorValues::volts(-10, 10, 0.05, 1, 1)); // Below zero.
}
static void spectrumLevels() {
    TEST_ASSERT_EQUAL_DOUBLE(0, CursorValues::spectrumDecibels(0));
    TEST_ASSERT_EQUAL_DOUBLE(-80, CursorValues::spectrumDecibels(1000));
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0, CursorValues::spectrumCodes(85, 1000));
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 100, CursorValues::spectrumCodes(85, 0));
    // B - A agrees with the delta Model::cursors() keeps: maximum / .85 * (yA - yB) / 1000.
    const double a = CursorValues::spectrumCodes(85, 250), b = CursorValues::spectrumCodes(85, 750);
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 85 / .85 * (250 - 750) / 1000.0, b - a);
}

static void rollViewportZeroAndHoldPan() {
    FrameMetadata m;
    m.samples = 20001;
    m.ring = m.samples;
    m.samplesPerSecond = {10000, 1}; // 10 kS/s
    m.timebaseNs = 200000000ULL;     // 200 ms/div -> 2.0 s span
    m.rolling = true;
    m.channels[0].enabled = true;
    Options o;
    for (uint32_t phase : {0U, 17U, 63U, 127U}) {
        m.rollPhase = phase;
        Viewport v;
        TEST_ASSERT_TRUE(v.calculate(m, o, 300, 145));
        const auto zero = CursorValues::zeroQ16(m.rolling, m.triggered, m.pretriggerKnown, m.samples,
                                                m.triggerIndex, m.pretrigger, v.phaseQ16, v.rollShiftQ16);
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0.0, CursorValues::seconds(v.position(v.width - 1), zero, 10000.0));
        TEST_ASSERT_DOUBLE_WITHIN(1e-6, -2.0, CursorValues::seconds(v.position(0), zero, 10000.0));
    }
    // Panned left under HOLD: right edge reads negative time matching the pan offset.
    o.panPpb = -Options::PanFull / 4; // -25% of full record
    Viewport panned;
    TEST_ASSERT_TRUE(panned.calculate(m, o, 300, 145));
    const auto zero = CursorValues::zeroQ16(m.rolling, m.triggered, m.pretriggerKnown, m.samples,
                                            m.triggerIndex, m.pretrigger, panned.phaseQ16, panned.rollShiftQ16);
    TEST_ASSERT_TRUE(CursorValues::seconds(panned.position(panned.width - 1), zero, 10000.0) < -0.4);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(triggeredZeroIsTheCrossing);
    RUN_TEST(untriggeredUsesThePretrigger);
    RUN_TEST(rollZeroIsTheNewestPoint);
    RUN_TEST(levelsAreScaledByTheProbe);
    RUN_TEST(spectrumLevels);
    RUN_TEST(rollViewportZeroAndHoldPan);
    return UNITY_END();
}
