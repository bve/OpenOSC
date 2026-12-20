// A held record shown at a much faster time/div than its own (issue #628): the window follows every
// step, also below one sample interval.
#include "openosc/acquisition/timebases.hpp"
#include "openosc/ui/scope/display_scale.hpp"
#include "openosc/ui/scope/viewport.hpp"
#include <cmath>
#include <unity.h>

using namespace openosc;
using namespace openosc::plot;

void setUp() {}
void tearDown() {}

namespace {
constexpr unsigned Width = 300;
scope::FrameMetadata record(uint64_t timebaseNs, uint32_t rate) {
    scope::FrameMetadata m;
    m.samples = m.ring = 32768;
    m.timebaseNs = timebaseNs;
    m.samplesPerSecond = {rate, 1};
    m.channels[0].enabled = true;
    m.triggered = m.pretriggerKnown = true;
    m.triggerIndex = m.pretrigger = 16384;
    return m;
}
Options held(uint64_t ns, uint16_t zoom = 1) {
    Options o;
    o.heldTimebaseNs = ns;
    o.zoom = zoom;
    return o;
}
Viewport window(const scope::FrameMetadata &m, const Options &o, uint32_t phase = 0) {
    Viewport v;
    TEST_ASSERT_TRUE(v.calculate(m, o, Width, 200, phase));
    return v;
}
bool pending(const scope::FrameMetadata &m, const Options &o, const scope::FrameMetadata &next) {
    return DisplayScale::timePending(m, o, next, window(m, o));
}
double shownPs(const scope::FrameMetadata &m, const Options &o) { // The time/div on the Scale card.
    return DisplayScale::secondsPerDivision(window(m, o), m, o) * 1e12;
}
} // namespace

void test_window_follows_every_step() {
    const scope::FrameMetadata records[] = {record(1000000, 3225806), record(2000000, 1612903), record(5000000, 653595),
                                            record(20000000, 163398)};
    for (const auto &m : records) {
        uint64_t span = 0;
        for (const uint64_t ns : scope::Timebases::Values) {
            if (ns >= m.timebaseNs) break;
            const auto v = window(m, held(ns));
            TEST_ASSERT_TRUE(v.spanQ16 > span); // Each step changes the window.
            span = v.spanQ16;
            TEST_ASSERT_EQUAL_INT64(int64_t(ns) * 1000, std::llround(shownPs(m, held(ns))));
        }
    }
}

// Only a record shown faster than its own time/div goes below one interval: RUN keeps its window.
void test_own_timebase_keeps_one_interval() {
    const auto m = record(10, 200000000);
    TEST_ASSERT_EQUAL_UINT64(65536, window(m, held(0, 256)).spanQ16);
    TEST_ASSERT_EQUAL_UINT64(65536, window(m, held(25, 256)).spanQ16); // A faster step never widens it.
    TEST_ASSERT_EQUAL_INT64(500, std::llround(shownPs(m, held(0, 256)))); // Cut short: the real time/div.
}

void test_crossing_stays_at_the_trigger_place() {
    const uint32_t phase = 40000;
    for (const auto &m : {record(5000000, 653595), record(500000000, 6536)}) {
        const int64_t crossing = int64_t(m.triggerIndex) * 65536 - phase;
        const int x = window(m, held(1000000)).positionX(int64_t(m.triggerIndex) * 65536);
        for (const uint64_t ns : {10, 25, 50, 100}) TEST_ASSERT_INT_WITHIN(1, x, window(m, held(ns), phase).positionX(crossing));
    }
}

// A record too slow for the fastest steps stops at the minimum, shows its real time/div and marks
// the next one as pending.
void test_slow_record_stops_at_the_minimum() {
    const auto m = record(500000000, 6536);
    scope::FrameMetadata next = m;
    next.timebaseNs = 10;
    TEST_ASSERT_EQUAL_UINT64(Viewport::MinimumHeldSpanQ16, window(m, held(10)).spanQ16);
    TEST_ASSERT_EQUAL_INT64(std::llround(1e11 / 64 / 6536), std::llround(shownPs(m, held(10))));
    TEST_ASSERT_TRUE(pending(m, held(10), next));
    next.timebaseNs = 1000;
    TEST_ASSERT_FALSE(pending(m, held(1000), next));
}

// X-Y draws a line between two points, and Points only samples: one interval, its real time/div, the
// next one pending.
void keepsOneInterval(Options o) {
    const auto m = record(1000000, 3225806);
    scope::FrameMetadata next = m;
    next.timebaseNs = 10;
    TEST_ASSERT_EQUAL_UINT64(65536, window(m, o).spanQ16);
    TEST_ASSERT_EQUAL_INT64(31000, std::llround(shownPs(m, o)));
    TEST_ASSERT_TRUE(pending(m, o, next));
    next.timebaseNs = o.heldTimebaseNs = 100; // 100 ns/div asks for more than one interval.
    TEST_ASSERT_EQUAL_INT64(100000, std::llround(shownPs(m, o)));
    TEST_ASSERT_FALSE(pending(m, o, next));
}

void test_xy_keeps_one_interval() {
    auto o = held(10);
    o.mode = Mode::XY;
    keepsOneInterval(o);
}
void test_points_keep_one_interval() {
    auto o = held(10);
    o.style = Style::Points;
    keepsOneInterval(o);
}

// A zoomed-out window cut short by the record shows its real time/div.
void test_bounded_window_shows_its_own_span() {
    const auto m = record(1000000, 3225806); // 10.16 ms long.
    Options o;
    o.zoomOut = 2;
    TEST_ASSERT_EQUAL_INT64(std::llround(32767.0 / 3225806 / 10 * 1e12), std::llround(shownPs(m, o)));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_window_follows_every_step);
    RUN_TEST(test_own_timebase_keeps_one_interval);
    RUN_TEST(test_crossing_stays_at_the_trigger_place);
    RUN_TEST(test_slow_record_stops_at_the_minimum);
    RUN_TEST(test_xy_keeps_one_interval);
    RUN_TEST(test_points_keep_one_interval);
    RUN_TEST(test_bounded_window_shows_its_own_span);
    return UNITY_END();
}
