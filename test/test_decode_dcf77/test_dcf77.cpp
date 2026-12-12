#include "openosc/decode/export/csv_stream.hpp"
#include "openosc/decode/protocols/dcf77.hpp"
#include "openosc/decode/table_text.hpp"
#include "openosc/decode/threshold.hpp"
#include <unity.h>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace openosc;
using namespace openosc::decoding;
using namespace openosc::decoding::protocols;

namespace {
ResultSet result;
constexpr uint16_t Problems = uint16_t(ErrorFlags | NotChecked | FsLow | Note) | uint16_t(DecodeEvent::Cut);

void encodeBcd(uint8_t *dst, unsigned val, unsigned bits) {
    const unsigned ones = val % 10u, tens = val / 10u;
    for (unsigned i = 0; i < bits; ++i)
        dst[i] = i < 4u ? uint8_t((ones >> i) & 1u) : uint8_t((tens >> (i - 4u)) & 1u);
}

uint8_t parity(const uint8_t *src, unsigned from, unsigned to) {
    uint8_t p = 0;
    for (unsigned i = from; i <= to; ++i) p ^= src[i] & 1u;
    return p;
}

std::vector<uint8_t> makeFrameBits(unsigned year, unsigned month, unsigned day, unsigned dow,
                                   unsigned hour, unsigned minute, bool dst,
                                   bool call = false, bool a1 = false, bool a2 = false) {
    std::vector<uint8_t> b(59, 0);
    b[15] = call ? 1 : 0;
    b[16] = a1 ? 1 : 0;
    b[17] = dst ? 1 : 0;
    b[18] = dst ? 0 : 1;
    b[19] = a2 ? 1 : 0;
    b[20] = 1;
    encodeBcd(&b[21], minute, 7);
    b[28] = parity(b.data(), 21, 27);
    encodeBcd(&b[29], hour, 6);
    b[35] = parity(b.data(), 29, 34);
    encodeBcd(&b[36], day, 6);
    b[42] = uint8_t(dow & 1u);
    b[43] = uint8_t((dow >> 1) & 1u);
    b[44] = uint8_t((dow >> 2) & 1u);
    encodeBcd(&b[45], month, 5);
    encodeBcd(&b[50], year % 100u, 8);
    b[58] = parity(b.data(), 36, 57);
    return b;
}

// Synthetic transition generator at `fsHz` sample rate (avoids storing millions of sample bytes in tests).
struct Stream {
    uint32_t fsHz = 500;
    bool inverted = false; // false = idle high (ESP8266 D4), true = idle low (active-high receiver)
    uint32_t pos = 0;
    std::vector<Transition> edges;

    uint8_t idleLvl() const { return inverted ? 0u : 1u; }
    uint8_t activeLvl() const { return inverted ? 1u : 0u; }
    uint32_t msToPts(uint32_t ms) const { return uint32_t((uint64_t(ms) * fsHz) / 1000u); }

    void idle(uint32_t ms) { pos += msToPts(ms); }
    void pulse(uint32_t activeMs, uint32_t periodMs = 1000) {
        edges.push_back({pos, activeLvl(), 0});
        pos += msToPts(activeMs);
        edges.push_back({pos, idleLvl(), 0});
        if (periodMs > activeMs) pos += msToPts(periodMs - activeMs);
    }
    void bit(uint8_t v, uint32_t periodMs = 1000) { pulse(v ? 200u : 100u, periodMs); }
    void minute(const std::vector<uint8_t> &bits, bool addBlank59 = true) {
        for (size_t i = 0; i < bits.size(); ++i) bit(bits[i], 1000u);
        if (addBlank59) idle(1000u);
    }
};

void runDecode(const Stream &s) {
    Dcf77Decoder dec;
    Dcf77Options opt;
    opt.inverted = s.inverted;
    const Rational fs{s.fsHz, 1};
    TEST_ASSERT_TRUE(dec.configure(opt, fs));
    result.reset(RecordKey{1, 1, 0, 0, s.pos, 0x1234, true}, 0, Protocol::Dcf77);
    result.samplesPerSecond = fs;
    result.samples = s.pos;
    result.processed = s.pos;
    result.status = DecodeStatus::Done;
    dec.start(result, s.idleLvl());
    dec.feed(s.edges.data(), unsigned(s.edges.size()), result);
    dec.finish(s.pos, result);
}

const DecodeEvent *firstOf(uint8_t kind) {
    for (unsigned i = 0; i < result.count(); ++i)
        if (result.event(i).kind == kind) return &result.event(i);
    return nullptr;
}
} // namespace

void setUp() {}
void tearDown() {}

void test_complete_minute_idle_high_d4() {
    // Matches the exact 2026-11-25 13:36 (Wed, STD) frame logged by ESP8266 dcf77-tx.
    const auto bits = makeFrameBits(2026, 11, 25, 3, 13, 36, false);
    Stream s;
    s.fsHz = 500;
    s.inverted = false;
    s.idle(500);
    // Pre-sync pulses + blank second 59 to establish minute-sync gap.
    s.bit(0);
    s.bit(1);
    s.idle(1000); // second 59
    s.minute(bits, true);
    s.bit(0); // bit 0 of next minute

    runDecode(s);
    const DecodeEvent *frag = firstOf(Dcf77Fragment);
    TEST_ASSERT_NOT_NULL(frag);
    TEST_ASSERT_EQUAL_UINT(2, Dcf77Decoder::bits(*frag));
    TEST_ASSERT_BITS_HIGH(DecodeEvent::Cut, frag->flags);

    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_LOW(Problems, e->flags);
    TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::bits(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::hasMinute(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::hasHour(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::hasDate(*e));
    TEST_ASSERT_EQUAL_UINT(26, Dcf77Decoder::year(*e));
    TEST_ASSERT_EQUAL_UINT(11, Dcf77Decoder::month(*e));
    TEST_ASSERT_EQUAL_UINT(25, Dcf77Decoder::day(*e));
    TEST_ASSERT_EQUAL_UINT(3, Dcf77Decoder::dow(*e));
    TEST_ASSERT_EQUAL_UINT(13, Dcf77Decoder::hour(*e));
    TEST_ASSERT_EQUAL_UINT(36, Dcf77Decoder::minute(*e));
    TEST_ASSERT_FALSE(Dcf77Decoder::cest(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::cet(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::p1Ok(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::p2Ok(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::p3Ok(*e));
    TEST_ASSERT_EQUAL_UINT8(8, e->count);

    // Verify TableText row, label, detail, and CSV export.
    TableText::Line row{}, lbl{}, d0{}, d1{};
    unsigned idx = 0;
    for (unsigned i = 0; i < result.count(); ++i)
        if (result.event(i).kind == Dcf77Frame) { idx = i; break; }
    TableText::row(result, idx, TableText::unit(result), false, row);
    TEST_ASSERT_NOT_NULL(std::strstr(row, "1336"));
    TEST_ASSERT_NOT_NULL(std::strstr(row, "2026-11-25 13:36 Wed"));
    TEST_ASSERT_NOT_NULL(std::strstr(row, "ok"));

    TableText::label(result, idx, lbl, sizeof lbl, 16);
    TEST_ASSERT_EQUAL_STRING("13:36", lbl);

    Settings st;
    st.protocol = Protocol::Dcf77;
    TEST_ASSERT_TRUE(TableText::detail(result, idx, st, 5, d0));
    TEST_ASSERT_NOT_NULL(std::strstr(d0, "2026-11-25 13:36 Wed CET"));
    TEST_ASSERT_TRUE(TableText::detail(result, idx, st, 6, d1));
    TEST_ASSERT_NOT_NULL(std::strstr(d1, "P1:ok P2:ok P3:ok"));

    exporting::DecodeCsvStream csv;
    exporting::CsvContext ctx;
    TEST_ASSERT_TRUE(csv.begin(result, ctx));
    std::string out;
    uint8_t buf[128];
    while (const size_t n = csv.read(buf, sizeof buf)) out.append(reinterpret_cast<const char *>(buf), n);
    TEST_ASSERT_NOT_NULL(std::strstr(out.c_str(), "# protocol=dcf77"));
    TEST_ASSERT_NOT_NULL(std::strstr(out.c_str(), "dcf77_frame"));
    TEST_ASSERT_NOT_NULL(std::strstr(out.c_str(), ",1336,16,")); // BCD HHMM in id_hex.
}

void test_dst_and_inverted_polarity() {
    const auto bits = makeFrameBits(2026, 7, 15, 3, 23, 59, true, true, true, false);
    Stream s;
    s.fsHz = 200;
    s.inverted = true; // Active-high pulses (idle low)
    s.idle(500);
    s.bit(0);
    s.idle(1000); // minute sync gap
    s.minute(bits, false); // record ends right after bit 58

    runDecode(s);
    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_LOW(Problems, e->flags);
    TEST_ASSERT_EQUAL_UINT(26, Dcf77Decoder::year(*e));
    TEST_ASSERT_EQUAL_UINT(7, Dcf77Decoder::month(*e));
    TEST_ASSERT_EQUAL_UINT(15, Dcf77Decoder::day(*e));
    TEST_ASSERT_EQUAL_UINT(23, Dcf77Decoder::hour(*e));
    TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::minute(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::cest(*e));
    TEST_ASSERT_FALSE(Dcf77Decoder::cet(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::callBit(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::dstAnnounce(*e));
    TEST_ASSERT_FALSE(Dcf77Decoder::leapAnnounce(*e));
}

void test_parity_and_framing_errors() {
    // Flip P1 (minute parity) -> ParityError
    auto bits = makeFrameBits(2026, 12, 12, 6, 12, 55, false);
    bits[28] ^= 1u;
    Stream s;
    s.bit(0);
    s.idle(1000);
    s.minute(bits, true);
    s.bit(0);
    runDecode(s);
    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_HIGH(ParityError, e->flags);
    TEST_ASSERT_FALSE(Dcf77Decoder::p1Ok(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::p2Ok(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::p3Ok(*e));
    TEST_ASSERT_EQUAL_STRING("PE", TableText::code(*e));

    // Corrupt start bit 20 -> Framing
    auto badStart = makeFrameBits(2026, 12, 12, 6, 12, 55, false);
    badStart[20] = 0;
    Stream s2;
    s2.bit(0);
    s2.idle(1000);
    s2.minute(badStart, false);
    runDecode(s2);
    const DecodeEvent *e2 = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e2);
    TEST_ASSERT_BITS_HIGH(Framing, e2->flags);
}

void test_partial_synced_frame_cut() {
    const auto bits = makeFrameBits(2026, 12, 12, 6, 14, 22, false);
    Stream s;
    s.bit(0);
    s.idle(1000); // minute sync
    for (unsigned i = 0; i < 40; ++i) s.bit(bits[i]); // stops after hour+P2
    runDecode(s);
    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_HIGH(DecodeEvent::Cut, e->flags);
    TEST_ASSERT_EQUAL_UINT(40, Dcf77Decoder::bits(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::hasHour(*e));
    TEST_ASSERT_TRUE(Dcf77Decoder::hasMinute(*e));
    TEST_ASSERT_FALSE(Dcf77Decoder::hasDate(*e));
    TEST_ASSERT_EQUAL_UINT(14, Dcf77Decoder::hour(*e));
    TEST_ASSERT_EQUAL_UINT(22, Dcf77Decoder::minute(*e));
}

void test_sample_rate_limits() {
    Dcf77Decoder dec;
    Dcf77Options opt;
    TEST_ASSERT_FALSE(dec.configure(opt, Rational{10, 1}));   // 100 ms = 1 pt -> refused
    TEST_ASSERT_TRUE(dec.configure(opt, Rational{25, 1}));    // 100 ms = 2.5 pts -> accepted (FsLow)
    TEST_ASSERT_TRUE(dec.configure(opt, Rational{500, 1}));   // 500 S/s -> accepted cleanly
    TEST_ASSERT_TRUE(dec.configure(opt, Rational{100000, 1})); // 100 kS/s -> accepted cleanly
}

void test_streaming_snapshot_does_not_disturb_frame() {
    const auto bits = makeFrameBits(2026, 12, 12, 6, 13, 45, false);
    Stream s;
    s.fsHz = 200;
    s.inverted = false;
    s.idle(500);
    s.bit(0);
    s.idle(1000); // minute sync
    s.minute(bits, true);
    s.bit(0);

    Dcf77Decoder dec;
    Dcf77Options opt;
    const Rational fs{s.fsHz, 1};
    TEST_ASSERT_TRUE(dec.configure(opt, fs));
    result.reset(RecordKey{1, 1, 0, 0, s.pos, 0x1234, true}, 0, Protocol::Dcf77);
    result.samplesPerSecond = fs;
    dec.start(result, s.idleLvl());

    // Feed edges in small incremental chunks (simulating 17 Hz Roll snapshots) and snapshot mid-minute.
    bool sawPartialHour = false;
    for (size_t i = 0; i < s.edges.size(); i += 4) {
        const size_t n = (i + 4 <= s.edges.size()) ? 4 : (s.edges.size() - i);
        dec.feed(&s.edges[i], unsigned(n), result);
        DecodeEvent snap;
        uint8_t raw[8] = {};
        unsigned rawBytes = 0;
        if (dec.snapshot(snap, raw, rawBytes, 0) && snap.kind == Dcf77Frame &&
            Dcf77Decoder::bits(snap) >= 36 && Dcf77Decoder::bits(snap) < 59) {
            TEST_ASSERT_TRUE(Dcf77Decoder::hasHour(snap));
            TEST_ASSERT_TRUE(Dcf77Decoder::hasMinute(snap));
            TEST_ASSERT_EQUAL_UINT(13, Dcf77Decoder::hour(snap));
            TEST_ASSERT_EQUAL_UINT(45, Dcf77Decoder::minute(snap));
            sawPartialHour = true;
        }
    }
    TEST_ASSERT_TRUE(sawPartialHour);
    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_LOW(Problems, e->flags);
    TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::bits(*e));
    TEST_ASSERT_EQUAL_UINT(13, Dcf77Decoder::hour(*e));
    TEST_ASSERT_EQUAL_UINT(45, Dcf77Decoder::minute(*e));
    TEST_ASSERT_EQUAL_UINT(12, Dcf77Decoder::day(*e));
    TEST_ASSERT_EQUAL_UINT(12, Dcf77Decoder::month(*e));
}

void test_glitch_ignored_and_wide_pulse_does_not_false_sync() {
    // 1. A short 10 ms glitch mid-second must not abort an in-progress synced minute.
    const auto bits = makeFrameBits(2026, 12, 12, 6, 15, 20, false);
    Stream s;
    s.fsHz = 500;
    s.idle(500);
    s.bit(0);
    s.idle(1000); // minute sync
    for (size_t i = 0; i < bits.size(); ++i) {
        if (i == 10) {
            s.pulse(bits[i] ? 200u : 100u, 500u);
            s.pulse(10u, 500u); // 10 ms RF spike mid-second (< 50 ms pulseMin_)
        } else {
            s.bit(bits[i], 1000u);
        }
    }
    s.idle(1000);
    s.bit(0);
    runDecode(s);
    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_LOW(ErrorFlags, e->flags);
    TEST_ASSERT_BITS_HIGH(DecodeEvent::Glitch, e->flags);
    TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::bits(*e));
    TEST_ASSERT_EQUAL_UINT(15, Dcf77Decoder::hour(*e));
    TEST_ASSERT_EQUAL_UINT(20, Dcf77Decoder::minute(*e));

    // 2. A 400 ms invalid wide pulse must clear prevPulseStart_ so the next valid pulse
    //    ~2 s after the previous good pulse does NOT falsely trigger minute sync.
    Stream s2;
    s2.fsHz = 500;
    s2.idle(500);
    s2.bit(0);          // t=0.5s (valid)
    s2.pulse(400u, 1000u); // t=1.5s (invalid > 260 ms)
    s2.bit(0);          // t=2.5s (2.0s after t=0.5s - must NOT false-sync!)
    s2.bit(1);          // t=3.5s
    runDecode(s2);
    TEST_ASSERT_NULL(firstOf(Dcf77Frame));
    TEST_ASSERT_NOT_NULL(firstOf(Dcf77Fragment));
}

void test_leap_second_60_pulse_minute() {
    // Legal leap-second minute: A2 (bit 19) = 1, followed by an extra 0-bit at second 59, then 2 s gap.
    const auto bits = makeFrameBits(2026, 12, 31, 4, 23, 59, false, false, false, true);
    Stream s;
    s.fsHz = 200;
    s.idle(500);
    s.bit(0);
    s.idle(1000); // minute sync
    s.minute(bits, false); // bits 0..58
    s.bit(0, 1000u);       // bit 59 = 0 (leap second)
    s.idle(1000u);         // blank second 60
    s.bit(0);              // next minute bit 0
    runDecode(s);
    const DecodeEvent *e = firstOf(Dcf77Frame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_BITS_LOW(Problems, e->flags);
    TEST_ASSERT_TRUE(Dcf77Decoder::leapAnnounce(*e));
    TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::bits(*e));
    TEST_ASSERT_EQUAL_UINT(23, Dcf77Decoder::hour(*e));
    TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::minute(*e));
}

void test_independent_polarity_setting_and_rebuild_from_bits() {
    Settings a, b;
    a.protocol = b.protocol = Protocol::Dcf77;
    a.enabled = b.enabled = 1;
    TEST_ASSERT_TRUE(a.valid());
    TEST_ASSERT_EQUAL_UINT32(a.hash(), b.hash());
    b.dcf77Inverted = 1;
    TEST_ASSERT_TRUE(b.valid());
    TEST_ASSERT_NOT_EQUAL(a.hash(), b.hash());
    TEST_ASSERT_TRUE(a != b);
    // Changing UART polarity must not change DCF77's own setting or Detail line.
    Settings c = a;
    c.uart.inverted = 1;
    TEST_ASSERT_EQUAL_UINT8(0, c.dcf77Inverted);

    // Round-trip buildFrameFromBits from packed raw bytes.
    const auto bits = makeFrameBits(2026, 12, 12, 6, 14, 47, false);
    uint8_t raw[8] = {};
    for (unsigned i = 0; i < 59u; ++i)
        if (bits[i]) raw[i / 8u] |= uint8_t(1u << (i % 8u));
    DecodeEvent rebuilt;
    Dcf77Decoder::buildFrameFromBits(raw, 59u, 100, 2000, 0, 3, rebuilt);
    TEST_ASSERT_EQUAL_UINT8(Dcf77Frame, rebuilt.kind);
    TEST_ASSERT_BITS_LOW(ErrorFlags, rebuilt.flags);
    TEST_ASSERT_EQUAL_UINT(14, Dcf77Decoder::hour(rebuilt));
    TEST_ASSERT_EQUAL_UINT(47, Dcf77Decoder::minute(rebuilt));
    TEST_ASSERT_EQUAL_UINT(26, Dcf77Decoder::year(rebuilt));
    TEST_ASSERT_EQUAL_UINT(3, groupOf(rebuilt));
}

void test_envelope_77k5_ook_am_alias_guard_and_squelch() {
    // Verify Fs alias guard rejects unusable rates (exact 500 S/s -> DC alias, 1000 S/s -> Nyquist
    // alias, 163.8 S/s -> < 250 S/s, 327.665 S/s -> 7.3 Hz from Nyquist) and accepts clean Roll rates.
    TEST_ASSERT_FALSE(EnvelopeStream::supportedRate(Rational{500, 1}));
    TEST_ASSERT_FALSE(EnvelopeStream::supportedRate(Rational{1000, 1}));
    TEST_ASSERT_FALSE(EnvelopeStream::supportedRate(Rational{1638, 10}));
    TEST_ASSERT_FALSE(EnvelopeStream::supportedRate(Rational{10000000, 30519})); // 327.665 S/s (10 s/div, near Nyquist)
    TEST_ASSERT_TRUE(EnvelopeStream::supportedRate(Rational{65536, 100}));       // 655.36 S/s (5 s/div)
    TEST_ASSERT_TRUE(EnvelopeStream::supportedRate(Rational{16384, 10}));        // 1638.4 S/s (2 s/div)
    TEST_ASSERT_TRUE(EnvelopeStream::supportedRate(Rational{16384, 1}));         // 16.384 kS/s (200 ms/div)
    TEST_ASSERT_TRUE(EnvelopeStream::supportedRate(Rational{200000, 1}));        // 200 kS/s (oversampled)

    const auto bits = makeFrameBits(2026, 12, 12, 6, 14, 15, false);
    const auto runCase = [&](Rational fs, double modDepth, bool squareWave, int ampCodes) {
        const double rate = fs.value();
        const uint32_t total = uint32_t(rate * 64.5);
        std::vector<uint16_t> samples(total);
        constexpr double TwoPi = 6.28318530717958647692;
        for (uint32_t i = 0; i < total; ++i) {
            const double t = double(i) / rate;
            bool inPulse = false;
            if (t >= 1.0 && t < 1.1) inPulse = true;
            else if (t >= 3.0 && t < 62.0) {
                const int sec = int(t - 3.0);
                const double frac = (t - 3.0) - sec;
                if (sec >= 0 && sec < 59 && frac < (bits[size_t(sec)] ? 0.200 : 0.100)) inPulse = true;
            } else if (t >= 63.0 && t < 63.1) {
                inPulse = true;
            }
            const double amp = ampCodes * (inPulse ? (1.0 - modDepth) : 1.0);
            const double s = std::sin(TwoPi * 77500.0 * t + 0.7);
            const double v = squareWave ? (s >= 0.0 ? amp * 0.5 : -amp * 0.5) : (amp * 0.5 * s);
            const int c = int(std::lround(v));
            const int8_t sc = int8_t(c < -127 ? -127 : c > 127 ? 127 : c);
            samples[i] = uint16_t(uint8_t(sc));
        }
        scope::FrameMetadata m;
        m.layout = scope::Layout::Linear;
        m.samples = total;
        m.ring = total;
        m.samplesPerSecond = fs;
        m.channels[0].enabled = true;
        m.channels[0].calibrated = true;
        m.channels[0].voltsPerCode = 0.03125;
        m.channels[0].zeroCode = 0.0;
        m.channels[0].coupling = scope::Coupling::Ac;
        const uint16_t *banks[4] = {samples.data(), nullptr, nullptr, nullptr};
        scope::FrameView frame(m, banks, total);
        TEST_ASSERT_TRUE(frame.valid());

        EnvelopeStream env;
        env.begin(fs, scope::Channel::Ch1);
        Dcf77Decoder dec;
        Dcf77Options opt;
        TEST_ASSERT_TRUE(dec.configure(opt, fs));
        result.reset(RecordKey{1, 1, 0, 0, total, 0xABCD, true}, 0, Protocol::Dcf77);
        result.samplesPerSecond = fs;
        Transition tr[ThresholdStream::Block + 1];
        bool started = false;
        for (uint32_t pos = 0; pos < total; pos += ThresholdStream::Block) {
            const uint32_t n = (total - pos < ThresholdStream::Block) ? (total - pos) : ThresholdStream::Block;
            const unsigned cnt = env.scan(frame, pos, n, tr);
            if (!started && env.initialLevel() >= 0) {
                dec.start(result, env.initialLevel());
                started = true;
            }
            if (started && cnt) dec.feed(tr, cnt, result);
        }
        TEST_ASSERT_TRUE(started);
        dec.finish(total, result);
        const DecodeEvent *e = firstOf(Dcf77Frame);
        TEST_ASSERT_NOT_NULL(e);
        TEST_ASSERT_BITS_LOW(Problems, e->flags);
        TEST_ASSERT_EQUAL_UINT(59, Dcf77Decoder::bits(*e));
        TEST_ASSERT_EQUAL_UINT(14, Dcf77Decoder::hour(*e));
        TEST_ASSERT_EQUAL_UINT(15, Dcf77Decoder::minute(*e));
    };
    runCase(Rational{16384, 10}, 1.0, true, 110);          // OOK square at 2 s/div
    runCase(Rational{16384, 10}, 0.80, false, 100);        // 80% AM sine at 2 s/div
    runCase(Rational{65536, 100}, 1.0, true, 110);         // OOK square at 5 s/div
    runCase(Rational{65536, 100}, 0.80, false, 100);       // 80% AM sine at 5 s/div

    // Squelch check: +-2 code ADC noise alone must produce zero transitions.
    const Rational fs{16384, 10};
    const uint32_t nNoise = 8192;
    std::vector<uint16_t> noise(nNoise);
    for (uint32_t i = 0; i < nNoise; ++i) noise[i] = uint16_t(uint8_t(int8_t((i % 5u) - 2)));
    scope::FrameMetadata nm;
    nm.layout = scope::Layout::Linear;
    nm.samples = nm.ring = nNoise;
    nm.samplesPerSecond = fs;
    nm.channels[0].enabled = nm.channels[0].calibrated = true;
    nm.channels[0].voltsPerCode = 0.03125;
    const uint16_t *nbanks[4] = {noise.data(), nullptr, nullptr, nullptr};
    scope::FrameView nframe(nm, nbanks, nNoise);
    EnvelopeStream nenv;
    nenv.begin(fs, scope::Channel::Ch1);
    Transition tr[ThresholdStream::Block + 1];
    unsigned totalEdges = 0;
    for (uint32_t pos = 0; pos < nNoise; pos += ThresholdStream::Block)
        totalEdges += nenv.scan(nframe, pos, (nNoise - pos < ThresholdStream::Block) ? (nNoise - pos) : ThresholdStream::Block, tr);
    TEST_ASSERT_EQUAL_UINT(0, totalEdges);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_complete_minute_idle_high_d4);
    RUN_TEST(test_dst_and_inverted_polarity);
    RUN_TEST(test_parity_and_framing_errors);
    RUN_TEST(test_partial_synced_frame_cut);
    RUN_TEST(test_sample_rate_limits);
    RUN_TEST(test_streaming_snapshot_does_not_disturb_frame);
    RUN_TEST(test_glitch_ignored_and_wide_pulse_does_not_false_sync);
    RUN_TEST(test_leap_second_60_pulse_minute);
    RUN_TEST(test_independent_polarity_setting_and_rebuild_from_bits);
    RUN_TEST(test_envelope_77k5_ook_am_alias_guard_and_squelch);
    return UNITY_END();
}
