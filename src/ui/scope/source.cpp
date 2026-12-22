#include "openosc/ui/scope/source.hpp"
#include "openosc/acquisition/adc_bus_glitch.hpp"
#include <algorithm>
#include <cmath>

namespace openosc::plot {
Source::Source(const scope::FrameView &frame, const Options &options, Statistics &statistics)
    : frame_(frame), options_(options), statistics_(statistics) {
    valid_ = frame.valid();
    const auto &metadata = frame.metadata();
    count_ = metadata.samples;
    origin_ = metadata.origin;
    ring_ = metadata.ring;
    mask_ = ring_ - 1;
    layout_ = metadata.layout;
    powerOfTwo_ = ring_ && (ring_ & (ring_ - 1)) == 0;
    for (unsigned i = 0; i < 4; ++i)
        banks_[i] = frame.bank(i);
    split_ = frame.split();
    const auto *c = frame.metadata().channels;
    for (unsigned i = 0; i < 2; ++i)
        enabled_[i] = read_[i] = c[i].enabled && options.channels[i].visible;
    bool compatible = c[0].enabled && c[1].enabled && c[0].calibrated == c[1].calibrated;
    if (compatible && c[0].calibrated) {
        const double ratio = c[1].voltsPerCode * c[1].probeNumerator * c[0].probeDenominator /
                             (c[0].voltsPerCode * c[0].probeNumerator * c[1].probeDenominator);
        compatible = std::isfinite(ratio) && ratio >= 1.0 / 16384 && ratio <= 16384 &&
                     std::abs(c[0].zeroCode) <= 32768 && std::abs(c[1].zeroCode) <= 32768;
        if (compatible) {
            combination_.ratioQ24 = int64_t(std::llround(ratio * 16777216));
            combination_.zero1Q8 = int32_t(std::lround(c[0].zeroCode * 256));
            combination_.zero2Q8 = int32_t(std::lround(c[1].zeroCode * 256));
        }
    } else if (compatible) {
        compatible = c[0].millivoltsPerDivision == c[1].millivoltsPerDivision &&
                     uint64_t(c[0].probeNumerator) * c[1].probeDenominator ==
                         uint64_t(c[1].probeNumerator) * c[0].probeDenominator;
    }
    op_ = options.math;
    advanced_ = options.showsMath() && op_ >= Math::Multiply;
    if (mathOfOne(op_)) { // One input: it alone must be there.
        input_ = reference_ = options.mathInput & 1U;
        enabled_[2] = options.showsMath() && c[input_].enabled && !(input_ && layout_ == scope::Layout::InterleavedCh1);
        if (enabled_[2]) read_[input_] = true;
    } else {
        enabled_[2] = options.showsMath() && compatible;
        if (enabled_[2]) {
            read_[0] = read_[1] = true;
            if (options.math == Math::Subtract) combination_.ratioQ24 = -combination_.ratioQ24;
        }
    }
    if (options.showsMath() && !enabled_[2]) issue_ = MathIssue::Inputs;
    for (unsigned i = 0; i < 2; ++i) zeroQ8_[i] = c[i].enabled ? int32_t(std::lround(c[i].zeroCode * 256)) : 0;
    // What one Q8 of the trace is worth: the reference input's volts at the probe tip (codes uncalibrated).
    const auto &r = c[reference_];
    const bool volts = r.calibrated;
    const double u = volts ? r.voltsPerCode / 256 * r.probeNumerator / r.probeDenominator : 1.0 / 256;
    unitPerQ8_ = u;
    unit_ = volts ? "V" : "cnt";
    if (op_ == Math::Multiply) { unitPerQ8_ = 32768 * u * u; unit_ = volts ? "V\xc2\xb2" : "cnt\xc2\xb2"; }
    else if (op_ == Math::Divide) { unitPerQ8_ = 1.0 / 4096; unit_ = ""; }
}
namespace {
constexpr double Pi = 3.14159265358979323846;
// The normal equations of the notch's fit, solved in place (Gaussian elimination, partial pivoting).
template <unsigned N> bool solve(double (&a)[N][N], double (&b)[N]) {
    for (unsigned k = 0; k < N; ++k) {
        unsigned p = k;
        for (unsigned i = k + 1; i < N; ++i) if (std::fabs(a[i][k]) > std::fabs(a[p][k])) p = i;
        if (!(std::fabs(a[p][k]) > 1e-9 * (std::fabs(a[0][0]) + 1))) return false;
        if (p != k) { for (unsigned j = 0; j < N; ++j) std::swap(a[k][j], a[p][j]); std::swap(b[k], b[p]); }
        for (unsigned i = k + 1; i < N; ++i) {
            const double f = a[i][k] / a[k][k];
            for (unsigned j = k; j < N; ++j) a[i][j] -= f * a[k][j];
            b[i] -= f * b[k];
        }
    }
    for (unsigned k = N; k-- > 0;) {
        double s = b[k];
        for (unsigned j = k + 1; j < N; ++j) s -= a[k][j] * b[j];
        b[k] = s / a[k][k];
    }
    return true;
}
} // namespace
double Source::niceStep(double wanted) {
    if (!(wanted > 0) || !std::isfinite(wanted)) return 1;
    double nice = std::pow(10.0, std::floor(std::log10(wanted)));
    for (const double m : {1.0, 2.0, 5.0, 10.0}) if (nice * m >= wanted * 0.999) return nice * m;
    return nice * 10;
}
int32_t Source::rawQ8(uint32_t index, unsigned channel) const {
    if (index >= count_) index = count_ ? count_ - 1 : 0;
    int32_t value = 0;
    if (layout_ == scope::Layout::InterleavedCh1) { frame_.interleavedQ8(index, value); return value - zeroQ8_[0]; }
    unsigned byte = byteAt(index, channel);
    if (__builtin_expect(scope::AdcBusGlitch::suspect(uint8_t(byte)), 0)) byte = resolved(uint8_t(byte), index, channel);
    return (byte < 128 ? int32_t(byte) : int32_t(byte) - 256) * 256 - zeroQ8_[channel];
}
// The span the projection reads ([first, last) points, `columnSamples` of them a column): the filters' warm-up,
// the integral's start and divisor, the derivative's step, the notch's fit. False: no trace (mathIssue()).
bool Source::prepareMath(uint32_t first, uint32_t last, double columnSamples) {
    if (!advanced_ || !enabled_[2]) return enabled_[2];
    const double fs = frame_.metadata().samplesPerSecond.value();
    first_ = std::min(first, count_); last_ = std::min(std::max(last, first_ + 1), count_);
    started_ = false;
    if (!(fs > 0) || count_ < 2) { enabled_[2] = false; issue_ = MathIssue::Inputs; return false; }
    const double u = unitPerQ8_;
    const bool volts = frame_.metadata().channels[reference_].calibrated;
    switch (op_) {
    case Math::Integral: { // The area from the screen's left edge, a whole screen of full scale at 32768.
        const double n = std::max<double>(1, last_ - first_);
        scale_ = 1 / n;
        unitPerQ8_ = u * n / fs; unit_ = volts ? "V\xc2\xb7s" : "cnt\xc2\xb7s";
        break;
    }
    case Math::Derivative: { // The change across one column, centred: its noise follows the zoom.
        const double cs = std::max(1.0, columnSamples);
        half_ = std::max<uint32_t>(1, uint32_t(std::lround(cs / 2)));
        scale_ = cs / (2.0 * half_);
        unitPerQ8_ = u * fs / cs; unit_ = volts ? "V/s" : "cnt/s";
        break;
    }
    case Math::LowPass: case Math::HighPass: { // Second-order Butterworth (bilinear transform).
        const double fc = MathFilter::CutoffsHz[std::min<unsigned>(options_.mathCutoff(), MathFilter::CutoffCount - 1)];
        if (fc >= 0.45 * fs) { enabled_[2] = false; issue_ = MathIssue::Cutoff; return false; }
        const double w = 2 * Pi * fc / fs, cw = std::cos(w), alpha = std::sin(w) / (2 * 0.70710678118654752);
        const double a0 = 1 + alpha;
        if (op_ == Math::LowPass) { b0_ = (1 - cw) / 2 / a0; b1_ = (1 - cw) / a0; }
        else { b0_ = (1 + cw) / 2 / a0; b1_ = -(1 + cw) / a0; }
        b2_ = b0_; a1_ = -2 * cw / a0; a2_ = (1 - alpha) / a0;
        warmup_ = uint32_t(std::min(262144.0, std::ceil(8 * fs / (2 * Pi * fc)))); // Eight time constants.
        break;
    }
    case Math::Notch50: case Math::Notch60: { // Mains hum and its 2nd and 3rd harmonics, fitted on screen.
        const double f0 = op_ == Math::Notch50 ? 50 : 60;
        omega_ = 2 * Pi * f0 / fs;
        if (last_ - first_ < fs / f0) { enabled_[2] = false; issue_ = MathIssue::Period; return false; }
        constexpr unsigned N = 7;
        double a[N][N]{}, b[N]{};
        const uint32_t stride = std::max<uint32_t>(1, (last_ - first_) / 65536);
        for (uint32_t i = first_; i < last_; i += stride) {
            const double s1 = std::sin(omega_ * i), c1 = std::cos(omega_ * i);
            const double basis[N] = {1, s1, c1, 2 * s1 * c1, c1 * c1 - s1 * s1, s1 * (3 - 4 * s1 * s1), c1 * (4 * c1 * c1 - 3)};
            const double x = rawQ8(i, input_);
            for (unsigned r = 0; r < N; ++r) { b[r] += basis[r] * x; for (unsigned k = r; k < N; ++k) a[r][k] += basis[r] * basis[k]; }
        }
        for (unsigned r = 0; r < N; ++r) for (unsigned k = 0; k < r; ++k) a[r][k] = a[k][r];
        if (!solve(a, b)) { enabled_[2] = false; issue_ = MathIssue::Period; return false; }
        for (unsigned k = 0; k < 6; ++k) harmonic_[k] = b[k + 1];
        break;
    }
    case Math::Average:
        window_ = MathFilter::Points[std::min<unsigned>(options_.mathPoints(), MathFilter::PointsCount - 1)];
        break;
    default: break;
    }
    return true;
}
void Source::restart(uint32_t index) {
    uint32_t start = index;
    switch (op_) {
    case Math::Integral: start = std::min(index, first_); sum_ = 0; break;
    case Math::LowPass: case Math::HighPass: {
        start = index > warmup_ ? index - warmup_ : 0;
        const double x = rawQ8(start, input_);
        x1_ = x2_ = x; y1_ = y2_ = op_ == Math::LowPass ? x : 0; // Settled on the first point.
        break;
    }
    case Math::Notch50: case Math::Notch60: sin_ = std::sin(omega_ * start); cos_ = std::cos(omega_ * start); break;
    case Math::Average: {
        sum_ = 0;
        const int64_t from = int64_t(start) - window_ / 2;
        for (uint32_t k = 0; k < window_; ++k) sum_ += rawQ8(uint32_t(std::max<int64_t>(0, from + k)), input_);
        break;
    }
    default: break;
    }
    next_ = start;
    started_ = true;
}
int32_t Source::step(uint32_t n) {
    const double x = rawQ8(n, input_);
    double y = 0;
    switch (op_) {
    case Math::Integral: sum_ += x; y = sum_ * scale_; break;
    case Math::LowPass: case Math::HighPass:
        y = b0_ * x + b1_ * x1_ + b2_ * x2_ - a1_ * y1_ - a2_ * y2_;
        x2_ = x1_; x1_ = x; y2_ = y1_; y1_ = y;
        break;
    case Math::Notch50: case Math::Notch60: {
        const double s = sin_, c = cos_;
        y = x - (harmonic_[0] * s + harmonic_[1] * c + harmonic_[2] * 2 * s * c + harmonic_[3] * (c * c - s * s) +
                 harmonic_[4] * s * (3 - 4 * s * s) + harmonic_[5] * c * (4 * c * c - 3));
        const double cw = std::cos(omega_), sw = std::sin(omega_); // The next sample's angle.
        sin_ = s * cw + c * sw; cos_ = c * cw - s * sw;
        if (!(n & 4095)) { const double m = std::sqrt(sin_ * sin_ + cos_ * cos_); sin_ /= m; cos_ /= m; }
        break;
    }
    case Math::Average: {
        y = sum_ / window_;
        const int64_t out = int64_t(n) - window_ / 2, in = out + window_;
        sum_ += rawQ8(uint32_t(std::min<int64_t>(in, count_ - 1)), input_) - rawQ8(uint32_t(std::max<int64_t>(0, out)), input_);
        break;
    }
    default: break;
    }
    return Combination::clamp(std::llround(std::clamp(y, -2e9, 2e9)));
}
int32_t Source::mathAt(uint32_t index) {
    switch (op_) {
    case Math::Multiply: {
        const int64_t a = rawQ8(index, 0), b = int64_t(rawQ8(index, 1)) * combination_.ratioQ24 / 16777216;
        return Combination::clamp(a * b / 32768);
    }
    case Math::Divide: {
        const int64_t a = rawQ8(index, 0), b = int64_t(rawQ8(index, 1)) * combination_.ratioQ24 / 16777216;
        if (std::llabs(b) < 128) return a == 0 ? 0 : a > 0 ? MathLimitQ8 : -MathLimitQ8; // Under half a code.
        return Combination::clamp(a * 4096 / b);
    }
    case Math::Derivative: {
        const uint32_t lo = index >= half_ ? index - half_ : 0, hi = std::min(index + half_, count_ - 1);
        if (hi <= lo) return 0;
        return Combination::clamp(std::llround(double(rawQ8(hi, input_) - rawQ8(lo, input_)) * (2.0 * half_ / (hi - lo)) * scale_));
    }
    default: break;
    }
    if (started_ && index < next_ && next_ - index <= Kept) return kept_[index % Kept];
    // Far ahead: start again closer (warm-up), except the integral, which sums from the screen's edge.
    if (!started_ || index < next_ || (op_ != Math::Integral && index - next_ > 65536)) restart(index);
    while (next_ <= index) { kept_[next_ % Kept] = step(next_); ++next_; }
    return kept_[index % Kept];
}
double Source::mathDivisionQ8(int divisions) const {
    if (advanced_) { // Each operation's own reach (prepareMath): about one input's span, twice the derivative's.
        const double reach = (op_ == Math::Derivative ? 65536.0 : 32768.0) * (options_.mathView.removeDc ? 2 : 1);
        const double half = divisions * .5;
        return std::max(1.0, reach / (half - .25));
    }
    // Bound the sum or difference by the two ADC spans, including their recorded DC zeros.
    const bool add = options_.math == Math::Add;
    const int32_t low = combine(-32768, add ? -32768 : 32512);
    const int32_t high = combine(32512, add ? 32512 : -32768);
    // With DC removal, the visible mean can sit anywhere in this interval.
    const int32_t reach = options_.mathView.removeDc ? high - low : std::max(std::abs(low), std::abs(high));
    const double half = divisions * .5;
    // Calibrated MATH rounds up to the next preset, which usually supplies its own margin.
    const double fit = frame_.metadata().channels[0].calibrated ? half : half - .25;
    return std::max(1.0, reach / fit);
}
uint8_t Source::byteAt(uint32_t index, unsigned channel) const {
    uint32_t position = uint32_t(origin_ + index);
    position = powerOfTwo_ ? position & mask_ : position % ring_;
    if (layout_ == scope::Layout::FourByteBanks)
        return reinterpret_cast<const uint8_t *>(banks_[position & 3])[position >> 2];
    const uint16_t word =
        layout_ == scope::Layout::Linear ? banks_[0][position] : this->word(position);
    return uint8_t(word >> (channel * 8));
}
__attribute__((noinline, cold)) uint8_t Source::resolved(uint8_t byte, uint32_t index, unsigned channel) const {
    if (count_ < 2) return byte;
    return scope::AdcBusGlitch::resolve(byte, byteAt(index ? index - 1 : index + 1, channel),
                                        byteAt(index + 1 < count_ ? index + 1 : index - 1, channel));
}
bool Source::sample(uint32_t index, int32_t (&v)[3]) {
    if (!valid_ || index >= count_)
        return false;
    v[0] = v[1] = v[2] = 0;
    if (!read_[0] && !read_[1])
        return true;
    if (layout_ == scope::Layout::InterleavedCh1) { // CH1 alone: the frame's own pairs, correction and bus rule.
        if (!frame_.interleavedQ8(index, v[0])) return false;
        ++statistics_.sourceReads;
        return true;
    }
    uint32_t position = uint32_t(origin_ + index);
    position = powerOfTwo_ ? position & mask_ : position % ring_;
    uint16_t word;
    if (layout_ == scope::Layout::FourByteBanks) {
        // The one enabled channel's byte, placed in that channel's half of the word.
        const uint8_t byte = reinterpret_cast<const uint8_t *>(banks_[position & 3])[position >> 2];
        word = read_[1] ? uint16_t(byte << 8) : byte;
    } else {
        word = layout_ == scope::Layout::Linear ? banks_[0][position] : this->word(position);
    }
    for (unsigned c = 0; c < 2; ++c)
        if (read_[c]) {
            unsigned byte = (word >> (c * 8)) & 255;
            if (__builtin_expect(scope::AdcBusGlitch::suspect(uint8_t(byte)), 0))
                byte = resolved(uint8_t(byte), index, c);
            const int raw = byte < 128 ? int(byte) : int(byte) - 256;
            v[c] = int32_t(raw) * 256;
            ++statistics_.sourceReads;
        }
    if (enabled_[2]) v[2] = advanced_ ? mathAt(index) : combine(v[0], v[1]);
    return true;
}
} // namespace openosc::plot
