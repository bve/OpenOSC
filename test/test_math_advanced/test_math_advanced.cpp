// Advanced MATH (docs/SCOPE_MATH.md) through plot::Source: the product and quotient of two inputs, the integral,
// derivative, filters, mains notch and average of one, their units and reach, and the refusals.
#include "openosc/ui/scope/source.hpp"
#include <unity.h>
#include <cmath>
#include <vector>

using namespace openosc;
using namespace openosc::plot;
void setUp() {}
void tearDown() {}
namespace {
constexpr double Pi = 3.14159265358979323846;
struct Record {
    std::vector<uint16_t> words;
    scope::FrameMetadata metadata;
    const uint16_t *banks[4]{};
    template <class F, class G> Record(uint32_t samples, uint32_t rate, F ch1, G ch2) : words(samples) {
        for (uint32_t i = 0; i < samples; ++i)
            words[i] = uint16_t(uint8_t(int8_t(std::lround(std::clamp(ch1(i), -128.0, 127.0)))) |
                                uint16_t(uint8_t(int8_t(std::lround(std::clamp(ch2(i), -128.0, 127.0))))) << 8);
        metadata.samples = metadata.ring = samples;
        metadata.samplesPerSecond = {rate, 1};
        metadata.layout = scope::Layout::Linear;
        for (auto &c : metadata.channels) { c.enabled = c.calibrated = true; c.voltsPerCode = 0.04; c.millivoltsPerDivision = 1000; }
        banks[0] = words.data();
    }
    scope::FrameView view() const { return scope::FrameView(metadata, banks, words.size()); }
};
Options with(Math m, unsigned input = 0) {
    Options o; o.math = m; o.mathInput = uint8_t(input); return o;
}
double volts(int32_t q8, const Source &s) { return q8 * s.mathUnitPerQ8(); }
} // namespace

void test_product_and_quotient_in_their_units() {
    const Record r(4000, 1000000, [](uint32_t) { return 50.0; }, [](uint32_t) { return 25.0; }); // 2 V and 1 V.
    Statistics st;
    auto frame = r.view();
    auto o = with(Math::Multiply);
    Source m(frame, o, st);
    TEST_ASSERT_TRUE(m.enabled(2) && m.advanced() && m.prepareMath(0, 4000, 13));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 2.0, volts(m.mathAt(100), m)); // 2 V x 1 V = 2 V².
    TEST_ASSERT_EQUAL_STRING("V\xc2\xb2", m.mathUnit());
    o = with(Math::Divide);
    Source d(frame, o, st);
    TEST_ASSERT_TRUE(d.prepareMath(0, 4000, 13));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 2.0, volts(d.mathAt(100), d)); // 2 V / 1 V.
    TEST_ASSERT_EQUAL_STRING("", d.mathUnit());
}
void test_integral_and_derivative_of_a_ramp() {
    // CH1 a ramp of one code (0.04 V) a sample at 1 MS/s: 40 kV/s. Then a flat 1 V, integrated from the left edge.
    const Record r(200, 1000000, [](uint32_t i) { return -100.0 + i; }, [](uint32_t) { return 0.0; });
    Statistics st;
    auto frame = r.view();
    auto o = with(Math::Derivative);
    Source s(frame, o, st);
    TEST_ASSERT_TRUE(s.prepareMath(0, 200, 6.7));
    TEST_ASSERT_DOUBLE_WITHIN(400, 40000, volts(s.mathAt(100), s));
    TEST_ASSERT_EQUAL_STRING("V/s", s.mathUnit());
    const Record flat(2000, 1000000, [](uint32_t) { return 25.0; }, [](uint32_t) { return 0.0; }); // 1 V.
    auto f = flat.view();
    o = with(Math::Integral);
    Source in(f, o, st);
    TEST_ASSERT_TRUE(in.prepareMath(500, 1500, 3.3));
    TEST_ASSERT_DOUBLE_WITHIN(2e-6, 1e-3, volts(in.mathAt(1499), in)); // 1 V for 1 ms: 1 mV·s.
    TEST_ASSERT_DOUBLE_WITHIN(2e-6, 0.5e-3, volts(in.mathAt(999), in));
    TEST_ASSERT_DOUBLE_WITHIN(2e-6, 0.25e-3, volts(in.mathAt(749), in)); // Backwards: summed again from the edge.
}
void test_filters_pass_and_stop() {
    // 1 kHz plus 50 kHz at 1 MS/s; low-pass at 5 kHz keeps the first, high-pass at 20 kHz the second.
    const auto signal = [](uint32_t i) { return 40 * std::sin(2 * Pi * 1000 * i / 1e6) + 40 * std::sin(2 * Pi * 50000 * i / 1e6); };
    const Record r(20000, 1000000, signal, [](uint32_t) { return 0.0; });
    Statistics st;
    auto frame = r.view();
    auto o = with(Math::LowPass);
    o.mathCutoff(8); // 5 kHz
    Source lp(frame, o, st);
    TEST_ASSERT_TRUE(lp.prepareMath(10000, 20000, 33));
    double worst = 0;
    for (uint32_t i = 10000; i < 20000; ++i)
        worst = std::max(worst, std::fabs(lp.mathAt(i) / 256.0 - 40 * std::sin(2 * Pi * 1000 * i / 1e6 - 0.3)));
    TEST_ASSERT_TRUE(worst < 16); // The 50 kHz part is down 40 dB; a small phase shift of the 1 kHz one.
    o = with(Math::HighPass);
    o.mathCutoff(10); // 20 kHz
    Source hp(frame, o, st);
    TEST_ASSERT_TRUE(hp.prepareMath(10000, 20000, 33));
    double low = 1e9, high = -1e9;
    for (uint32_t i = 10000; i < 20000; ++i) { low = std::min(low, hp.mathAt(i) / 256.0); high = std::max(high, hp.mathAt(i) / 256.0); }
    TEST_ASSERT_TRUE(high - low > 60 && high - low < 100); // The 50 kHz part (80 p-p), the 1 kHz one gone.
    o.mathCutoff(15); // 1 MHz: above half the rate.
    Source no(frame, o, st);
    TEST_ASSERT_FALSE(no.prepareMath(0, 20000, 33));
    TEST_ASSERT_EQUAL_INT(int(Source::MathIssue::Cutoff), int(no.mathIssue()));
}
void test_notch_removes_hum_and_keeps_the_signal() {
    // 50 Hz hum and its 3rd harmonic over a 1 kHz tone, at 100 kS/s, 40 ms on screen.
    const auto signal = [](uint32_t i) {
        const double t = i / 1e5;
        return 30 * std::sin(2 * Pi * 50 * t + 0.4) + 10 * std::sin(2 * Pi * 150 * t) + 20 * std::sin(2 * Pi * 1000 * t);
    };
    const Record r(4000, 100000, signal, [](uint32_t) { return 0.0; });
    Statistics st;
    auto frame = r.view();
    auto o = with(Math::Notch50);
    Source n(frame, o, st);
    TEST_ASSERT_TRUE(n.prepareMath(0, 4000, 13));
    double worst = 0;
    for (uint32_t i = 0; i < 4000; ++i) worst = std::max(worst, std::fabs(n.mathAt(i) / 256.0 - 20 * std::sin(2 * Pi * 1000 * i / 1e5)));
    TEST_ASSERT_TRUE(worst < 2.5); // Quantisation and the tone's leakage into the fit.
    TEST_ASSERT_FALSE(n.prepareMath(0, 1000, 3)); // 10 ms: less than one period.
    TEST_ASSERT_EQUAL_INT(int(Source::MathIssue::Period), int(n.mathIssue()));
}
void test_average_and_inputs() {
    const Record r(4000, 1000000, [](uint32_t i) { return (i & 1) ? 40.0 : -40.0; }, [](uint32_t) { return 20.0; });
    Statistics st;
    auto frame = r.view();
    auto o = with(Math::Average);
    o.mathPoints(3); // 16
    Source a(frame, o, st);
    TEST_ASSERT_TRUE(a.prepareMath(0, 4000, 13));
    for (uint32_t i = 100; i < 200; ++i) TEST_ASSERT_INT_WITHIN(1, 0, a.mathAt(i)); // A square of 2 points averaged away.
    o = with(Math::Average, 1);
    Source b(frame, o, st);
    TEST_ASSERT_TRUE(b.prepareMath(0, 4000, 13));
    TEST_ASSERT_INT_WITHIN(1, 20 * 256, b.mathAt(500)); // CH2's own.
    Record off = r;
    off.banks[0] = off.words.data();
    off.metadata.channels[1].enabled = false;
    auto offFrame = off.view();
    Source none(offFrame, o, st); // CH2 off: no trace, whatever CH1 does.
    TEST_ASSERT_FALSE(none.enabled(2));
    TEST_ASSERT_EQUAL_INT(int(Source::MathIssue::Inputs), int(none.mathIssue()));
    o = with(Math::Average, 0);
    Source one(offFrame, o, st); // CH1 alone is enough.
    TEST_ASSERT_TRUE(one.enabled(2));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_product_and_quotient_in_their_units);
    RUN_TEST(test_integral_and_derivative_of_a_ramp);
    RUN_TEST(test_filters_pass_and_stop);
    RUN_TEST(test_notch_removes_hum_and_keeps_the_signal);
    RUN_TEST(test_average_and_inputs);
    return UNITY_END();
}
