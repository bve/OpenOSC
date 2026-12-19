#include "openosc/generator/waveform.hpp"
#include <cmath>
#include <cstdio>
#include <numeric>
#include <limits>

namespace openosc::generator {
namespace {
using Dac = DacCapabilities;
unsigned dacPoints(const Settings &settings,uint32_t clock) {
    const double frequency=settings.frequencyHz.value();
    const uint32_t minimum=Dac::minimumDivider(clock);
    const double rate=double(clock)/minimum; // The fastest update at this clock.
    unsigned upper=frequency<=rate/Dac::MaximumPoints ? Dac::MaximumPoints : unsigned(rate/frequency);
    if (settings.shape==Shape::Triangle) upper &= ~1U;
    if (upper<Dac::MinimumPoints) return 0;
    unsigned selected=upper;
    // Compare count/divider pairs before the full PSC/ARR search. At low rates
    // timer quantization is already tiny; one full TimerPlan search suffices.
    if (clock/(frequency*upper)<=65536) {
        double best=std::numeric_limits<double>::infinity();
        for (unsigned count=upper; count>=Dac::MinimumPoints; --count) {
            if (settings.shape==Shape::Triangle && (count&1)) continue;
            const long divider=std::lround(clock/(frequency*count));
            if (divider<long(minimum) || divider>65536) continue;
            const double error=std::abs(double(clock)/(divider*count)-frequency);
            if (error>=best) continue;
            best=error; selected=count;
            if (!error) break;
        }
    }
    return selected;
}
// TIM6's update rate for `count` samples a period: frequency x count, exact when it fits 32 bits. A
// fractional frequency's exact rate often does not (6727.487 Hz = 6727487/1000 Hz x 1024 samples; GitHub
// #38: about 6 % of fractional settings were refused although the DAC plays them): it is then the nearest
// rate whose numerator fits, within about one part in 10^9 of it, far below the timer's own PSC/ARR
// quantization (the applied frequency is reported from the plan). False only for a rate no 32-bit
// rational holds (none the DAC reaches: at most 10 MS/s).
bool updateRate(const Rational &frequency, unsigned count, Rational &rate) {
    uint64_t numerator = uint64_t(frequency.numerator) * count, denominator = frequency.denominator;
    const uint64_t common = std::gcd(numerator, denominator);
    numerator /= common; denominator /= common;
    if (numerator > UINT32_MAX) {
        const uint64_t whole = numerator / denominator;
        if (!whole || whole > UINT32_MAX) return false;
        const uint64_t scaled = UINT32_MAX / (whole + 1); // The new denominator: numerator stays below 2^32.
        const uint64_t next = whole * scaled + ((numerator % denominator) * scaled + denominator / 2) / denominator;
        const uint64_t reduced = std::gcd(next, scaled);
        numerator = next / reduced; denominator = scaled / reduced;
    }
    if (numerator > UINT32_MAX || denominator > UINT32_MAX) return false;
    rate = {uint32_t(numerator), uint32_t(denominator)};
    return true;
}
}
bool Settings::valid() const {
    return static_cast<unsigned>(shape) < ShapeCount && frequencyHz.valid() &&
           ArbitraryLimits::rate(arbitrarySamplesPerSecond) &&
           unsigned(level) <= unsigned(Level::Custom) && unsigned(squareDrive) <= unsigned(SquareDrive::Pwm) &&
           minimumCode <= maximumCode && maximumCode <= 4095 && dutyPermille <= 1000 && amplitudeMillivolts <= 5000 &&
           unsigned(sweep) <= unsigned(SweepMode::Log) && unsigned(sweepDirection) <= unsigned(SweepDirection::UpDown) &&
           sweepStartHz >= 1 && sweepStopHz >= 1 && sweepStartHz <= 10000000 && sweepStopHz <= 10000000 &&
           sweepTenths >= 1 && sweepTenths <= 6000 && fullScaleMillivolts >= 1000 && fullScaleMillivolts <= 2600 &&
           burstIdle <= MaximumBurstCycles && (!burstCycles || burstCycles + burstIdle <= MaximumBurstCycles) &&
           // Only the ZT703S DAC sweeps and bursts; not together, not the Arbitrary waveform.
           ((!sweeping() && !bursting()) || (board::Current::Features.generator != board::GeneratorDriver::SerialModule && !(sweeping() && bursting()) && !arbitrary()));
}
bool DacCapabilities::accepts(const Settings &s, uint32_t timerHz) {
    if (!s.valid()) return false;
    if (s.arbitrary()) return DacArbitraryLimits::rate(s.arbitrarySamplesPerSecond, timerHz); // The codes are the waveform's.
    const Level level = limitLevel(s);
    if (s.sweeping()) { // The ends: the highest sets the points a cycle (at least MinimumPoints at the fastest update).
        const double top = double(maximumMillihertz(s.shape, level, timerHz)) / 1000;
        return s.sweepHighHz() <= top && s.sweepLowHz() >= MinimumMillihertz / 1000.0;
    }
    const double millihertz = s.frequencyHz.value() * 1000;
    return millihertz >= MinimumMillihertz && millihertz <= double(maximumMillihertz(s.shape, level, timerHz));
}
CodeRange Levels::codes(const Settings &s) {
    if (s.level == Level::Custom) return {s.minimumCode,s.maximumCode};
    if (s.level == Level::Low) return {0,uint16_t(s.shape==Shape::Sine ? 1600 : 1500)};
    if (s.level == Level::Dedicated && s.shape==Shape::Sine && kilohertz(s))
        return {600,3600};
    return {0,4000};
}
const char *Levels::label(Level level) {
    return level == Level::Low ? "1.0" : level == Level::Custom ? nullptr : "2.5";
}
bool WaveTable::build(const Settings &settings, uint16_t *samples, size_t count) {
    if (!settings.valid() || settings.arbitrary() || !samples || count < 2 || count > 4096)
        return false; // Arbitrary samples are loaded (ArbitraryBanks), never built.
    const auto codes=Levels::codes(settings);
    const double span = codes.maximum - codes.minimum;
    constexpr double pi = 3.1415926535897932384626433832795;
    // A burst table is `burstCycles` cycles then `burstIdle` idle ones of `cycle` samples each (count is
    // their exact multiple); every other table is one cycle.
    const size_t cycles = settings.bursting() ? size_t(settings.burstCycles) + settings.burstIdle : 1;
    if (count % cycles) return false;
    const size_t cycle = count / cycles;
    const size_t active = settings.bursting() ? size_t(settings.burstCycles) * cycle : count;
    for (size_t i = 0; i < count; ++i) {
        const size_t k = i % cycle;
        const double phase = double(k) / cycle;
        double normalized = 0;
        switch (settings.shape) {
        case Shape::Sine:
            normalized = .5 + .5 * std::sin(2 * pi * phase);
            break;
        case Shape::Square:
            normalized = k < (uint64_t(cycle)*settings.dutyPermille+500)/1000 ? 1 : 0;
            break;
        case Shape::Triangle:
            normalized = phase < .5 ? 2 * phase : 2 - 2 * phase;
            break;
        case Shape::HalfSine:
            normalized = phase < .5 ? std::sin(2 * pi * phase) : 0;
            break;
        case Shape::PositiveSine:
            normalized = std::sin(pi * phase);
            break;
        case Shape::Sawtooth:
            normalized = phase;
            break;
        case Shape::Arbitrary: break; // Refused above.
        }
        if (i >= active) normalized = settings.shape == Shape::Sine ? .5 : 0; // Idle: the sine's middle, the others' low level.
        const long value = std::lround(codes.minimum + span * normalized);
        samples[i] = value < codes.minimum   ? codes.minimum
                     : value > codes.maximum ? codes.maximum
                                                    : value;
    }
    return true;
}
// The sweep and the burst, both DAC samples at a chosen number of points a cycle.
// Sweep: one table for the whole sweep, its points a cycle those the highest frequency allows at the fastest
// update (the rate then follows the frequency, down to 1 S/s). The plan is the start's.
// Burst: `burstCycles` + `burstIdle` cycles of `points` samples in the 1024-sample table; `actualHz` is the
// cycle's frequency, `count` the whole table.
bool OutputPlan::calculateStreamed(const Settings &settings, uint32_t clock, OutputPlan &output) {
    const uint32_t minimum = Dac::minimumDivider(clock);
    const double fastest = double(clock) / minimum; // The fastest update, S/s.
    const bool sweep = settings.sweeping();
    const unsigned cycles = sweep ? 1 : unsigned(settings.burstCycles) + settings.burstIdle;
    const double frequency = sweep ? double(settings.sweepHighHz()) : settings.frequencyHz.value();
    if (!cycles || !(frequency > 0)) return false;
    unsigned points = Dac::MaximumPoints / cycles; // Table room.
    const double reach = fastest / frequency;      // What the update rate allows.
    if (double(points) > reach) points = unsigned(reach);
    if (settings.shape == Shape::Triangle) points &= ~1U;
    if (points < Dac::MinimumPoints) return false;
    if (!sweep) { // A burst: of the counts that fit, the one whose update period is nearest a whole number of ticks.
        double best = std::numeric_limits<double>::infinity();
        unsigned chosen = points;
        for (unsigned count = points, tried = 0; count >= Dac::MinimumPoints && tried < 200; --count) {
            if (settings.shape == Shape::Triangle && (count & 1)) continue;
            ++tried;
            const double divider = std::round(double(clock) / (frequency * count));
            if (divider < minimum) continue;
            const double error = std::fabs(double(clock) / (divider * count) - frequency);
            if (error >= best) continue;
            best = error; chosen = count;
            if (!error) break;
        }
        points = chosen;
    }
    OutputPlan candidate;
    candidate.count = uint16_t(points * cycles);
    const unsigned high = (points * settings.dutyPermille + 500) / 1000;
    if (settings.shape == Shape::Square && settings.dutyPermille && settings.dutyPermille < 1000 && (!high || high == points)) return false;
    Rational start = sweep ? Rational{settings.sweepDirection == SweepDirection::Down ? settings.sweepHighHz() : settings.sweepLowHz(), 1} : settings.frequencyHz;
    Rational rate;
    if (!updateRate(start, points, rate) || !TimerPlan::calculate(clock, rate, candidate.timer, minimum)) return false;
    uint64_t numerator = candidate.timer.actualHz.numerator, denominator = uint64_t(candidate.timer.actualHz.denominator) * points;
    const uint64_t reduced = std::gcd(numerator, denominator);
    candidate.actualHz = {numerator / reduced, denominator / reduced};
    candidate.points = uint16_t(points);
    output = candidate;
    return true;
}
bool OutputPlan::calculate(const Settings &settings, uint32_t clock, OutputPlan &output, unsigned points) {
    if (!clock || !settings.valid()) return false;
    OutputPlan candidate;
    if (settings.arbitrary()) { // One DAC update a sample, at the waveform's own rate: no table to fit.
        if (!DacArbitraryLimits::points(points) || !DacArbitraryLimits::rate(settings.arbitrarySamplesPerSecond, clock) ||
            !TimerPlan::calculate(clock, {settings.arbitrarySamplesPerSecond, 1}, candidate.timer, Dac::minimumDivider(clock)))
            return false;
        candidate.count = uint16_t(points);
        uint64_t numerator = candidate.timer.actualHz.numerator, denominator = uint64_t(candidate.timer.actualHz.denominator) * points;
        const uint64_t reduced = std::gcd(numerator, denominator);
        candidate.actualHz = {numerator / reduced, denominator / reduced};
        output = candidate;
        return true;
    }
    const Level limitLevel = Dac::limitLevel(settings);
    if (!settings.sweeping() && settings.frequencyHz.value()*1000>DacCapabilities::maximumMillihertz(settings.shape,limitLevel,clock))
        return false;
    if (settings.sweeping() || settings.bursting()) return calculateStreamed(settings, clock, output);
    candidate.pwm = Levels::pwm(settings);
    if (candidate.pwm) {
        if (!TimerPlan::calculate(clock, settings.frequencyHz, candidate.timer, 2))
            return false;
        const uint32_t period = candidate.timer.reload + 1U;
        candidate.compare = (uint64_t(period) * settings.dutyPermille + 500) / 1000;
        if (settings.dutyPermille > 0 && settings.dutyPermille < 1000 &&
            (!candidate.compare || candidate.compare == period))
            return false;
        candidate.actualHz = {candidate.timer.actualHz.numerator, candidate.timer.actualHz.denominator};
    } else {
        candidate.count=dacPoints(settings,clock);
        if (!candidate.count) return false;
        const unsigned high=(unsigned(candidate.count)*settings.dutyPermille+500)/1000;
        if (settings.shape==Shape::Square && settings.dutyPermille && settings.dutyPermille<1000 &&
            (!high || high==candidate.count)) return false;
        Rational rate;
        if (!updateRate(settings.frequencyHz, candidate.count, rate) ||
            !TimerPlan::calculate(clock, rate, candidate.timer, Dac::minimumDivider(clock)))
            return false;
        uint64_t numerator = candidate.timer.actualHz.numerator;
        uint64_t denominator = uint64_t(candidate.timer.actualHz.denominator) * candidate.count;
        const uint64_t reduced = std::gcd(numerator, denominator);
        candidate.actualHz = {numerator / reduced, denominator / reduced};
    }
    output = candidate;
    return true;
}
} // namespace openosc::generator
