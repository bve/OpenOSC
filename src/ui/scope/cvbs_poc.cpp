#include "openosc/ui/scope/cvbs_poc.hpp"
#include "openosc/ui/scope/cvbs_colour.hpp"
#include "openosc/ui/scope/cvbs_profile.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>

// The histogram is needed only while acquiring levels, not by the locked scan.
// Keep it with the plot workspace instead of reducing DTCM's stack reserve.
// NOLOAD on the instrument: decodeImpl clears it before counting any samples.
#if !defined(__arm__)
#define CVBS_LEVEL_STORAGE
#elif defined(OPENOSC_GD32H737)
#define CVBS_LEVEL_STORAGE __attribute__((section(".gd32_cpu_axi.plot")))
#else
#define CVBS_LEVEL_STORAGE __attribute__((section(".scope_plot")))
#endif

namespace openosc::plot::cvbs_poc {
namespace {
uint8_t *image = nullptr;
alignas(32) uint32_t histogram[256] CVBS_LEVEL_STORAGE;
uint32_t lines[640];
bool ready = false, rgb = false;
ColourMode colour=ColourMode::Fast;
bool haveThreshold = false;
int previousThreshold = 0, lockedBlack = 0, lockedWhite = 0;
uint32_t lockedRate = 0, lockedScale = 0;
double lockedZero = 0;

SignalInfo signal;
// Each accepted capture contains two consecutive V boundaries. Their phases,
// not alternation between arbitrarily spaced displayed pictures, establish 2:1
// interlace. Three distinct records must agree; a held record adds no evidence.
struct InterlaceHistory {
    uint32_t sequence=0;
    uint16_t family=0;
    uint8_t agreeing=0, uncertain=0;
    bool seen=false;
    bool update(uint32_t seq, uint16_t raster, bool exact, uint8_t first, uint8_t second) {
        if (family!=raster) { *this={}; family=raster; }
        if (seen && sequence==seq) return agreeing>=3;
        sequence=seq; seen=true;
        if (exact && first && second) {
            if (first!=second) { if(agreeing<3) ++agreeing; uncertain=0; }
            else { agreeing=0; uncertain=0; }
        } else if (++uncertain>=8) { agreeing=0; uncertain=8; }
        return agreeing>=3;
    }
} interlace;
int quantile(uint32_t n, unsigned percent) {
    const uint32_t target = uint32_t((uint64_t(n) * percent + 99) / 100);
    uint32_t total = 0;
    for (unsigned i=0;i<256;++i) { total += histogram[i]; if(total >= target) return int(i)-128; }
    return 127;
}
struct ScanLimits {
    uint32_t broadMin, broadMax, lineMin, lineMax, firstLine, groupGap, linePeriod, window, trackingEnd;
};
struct ScanResult {
    uint32_t nlines=0, group1=0, group2=0;
    uint8_t field1=0, field2=0;
};

// Sample the capture at a bounded interval; refine detected pulse edges against
// the original samples. FrameView keeps bank and glitch handling in one place.
template<bool Count, bool Sync>
__attribute__((noinline, optimize("O3")))
bool scan(const scope::FrameView &frame, int threshold, const ScanLimits &limit, ScanResult &result, uint32_t stride, bool track=false) {
    uint32_t start=0, group1=0, lastBroadStart=0, nextLine=0;
    bool inPulse=false, haveGroup=false, seenHigh=false;
    // As in Video Trigger, an initial run of broad pulses is not a new field.
    // A complete intervening non-broad pulse must precede its first broad pulse.
    bool lastBroad=true, haveLine=false;
    uint32_t lastLine=0, period=limit.linePeriod;
    result={};
    const uint32_t samples=frame.metadata().samples;
    for (uint32_t i=0;i<samples && (Count || !result.group2);i+=stride) {
        if constexpr (Sync && !Count) {
            if (track && nextLine && !inPulse && i < group1 + limit.trackingEnd) {
                while (nextLine + limit.window < i && nextLine < group1 + limit.trackingEnd)
                    nextLine += limit.linePeriod;
                if (nextLine < group1 + limit.trackingEnd && i + limit.window < nextLine) {
                    const uint32_t target = nextLine - limit.window;
                    i += ((target-i)/stride)*stride;
                }
            }
        }
        int16_t v;
        if (!frame.signedCode(scope::Channel::Ch1,i,v)) return false;
        if constexpr (Count) ++histogram[unsigned(v+128)];
        if constexpr (Sync) {
            if (result.group2) continue;
            const bool low=v<threshold;
            // Do not classify the truncated first pulse if capture began low.
            if (!seenHigh) { seenHigh=!low; continue; }
            if (low==inPulse) continue;
            uint32_t edge=i;
            if (i>=stride) for (uint32_t j=i-stride+1;j<i;++j) {
                int16_t sample;
                if (!frame.signedCode(scope::Channel::Ch1,j,sample)) return false;
                if ((sample<threshold)==low) { edge=j; break; }
            }
            if (low) { start=edge; inPulse=true; }
            else {
                inPulse=false;
                const uint32_t width=edge-start;
                const bool broad=width>limit.broadMin && width<limit.broadMax;
                const bool horizontal=width>limit.lineMin && width<limit.lineMax;
                if (broad && !lastBroad) {
                    uint8_t parity=0;
                    if (haveLine && start-lastLine<=8*period) {
                        const uint32_t delta=2*(start-lastLine);
                        const uint32_t halves=(delta+period/2)/period;
                        const uint32_t ideal=halves*period;
                        const uint32_t error=delta>ideal ? delta-ideal : ideal-delta;
                        if (error<=period/8) parity=(halves&1) ? 2 : 1;
                    }
                    if (!haveGroup) {
                        group1=start; result.group1=start; result.field1=parity; haveGroup=true;
                    } else if (start-lastBroadStart>limit.groupGap) {
                        result.group2=start; result.field2=parity;
                    }
                }
                // Remember every broad pulse to distinguish groups separated by a field.
                if (broad) lastBroadStart=start;
                if (horizontal) {
                    if (haveLine) {
                        const uint32_t delta=start-lastLine;
                        if (delta>limit.linePeriod*4/5 && delta<limit.linePeriod*6/5) period=delta;
                    }
                    lastLine=start; haveLine=true;
                    if (haveGroup && !result.group2 && result.nlines<640 && start>group1+limit.firstLine) {
                        lines[result.nlines++]=start;
                        if (track && start<group1+limit.trackingEnd) nextLine=start+period;
                    }
                }
                lastBroad=broad;
            }
        }
    }
    return true;
}
// Select the bank/correction path once per mono row, at local O3. Other views
// keep their existing compiler policy and FrameView remains the sole reader.
__attribute__((noinline,optimize("O3")))
bool monoRow(const scope::FrameView &frame,uint32_t start,uint32_t span,uint8_t *dest,const uint8_t *levels) {
    auto cursor=frame.cursor(scope::Channel::Ch1,start);unsigned x=0;
    return cursor.sampled(span,Width,[&](int16_t v){dest[x++]=levels[unsigned(v+128)];})==Width;
}

}
ColourMode colourMode() { return colour; }
void colourMode(ColourMode mode) { if(colour!=mode) { colour=mode; reset(); } }
bool colourActive() { return ready && rgb; }
const uint8_t *pixels() { return image; }
bool valid() { return ready; }
void reset() {
    cvbs_colour::invalidate();
    interlace={};
    ready=false; signal={}; haveThreshold=false;
}
const SignalInfo &signalInfo() { return signal; }
static bool decodeImpl(const scope::FrameView &frame, uint8_t *storage, size_t size) {
    ready = false; rgb=false; signal={};
    if (!storage || size < Width * Height) return false;
    image = storage;
    const auto &m = frame.metadata();
    if (!frame.valid() || !m.channels[0].enabled || !m.samplesPerSecond.valid() || m.samples < 40000) return false;
    const double rate = m.samplesPerSecond.value();
    if (rate < 2000000 || rate > 30000000) return false;
    const uint32_t broadMin = uint32_t(rate * .000020), lineMin = uint32_t(rate * .0000035);
    // Comparisons remain strict, including when a limit falls between sample points.
    const double broadUpper = rate * .000035, lineUpper = rate * .0000065;
    const uint32_t broadMax = uint32_t(broadUpper) + (broadUpper > uint32_t(broadUpper));
    const uint32_t lineMax = uint32_t(lineUpper) + (lineUpper > uint32_t(lineUpper));
    const uint32_t firstLine = uint32_t(rate * .001), groupGap = uint32_t(uint64_t(rate) * 5 / 1000);
    // Resume a full sync scan before the shorter 525-line vertical interval;
    // predicted H-only windows must not skip its equalising/broad pulses.
    const ScanLimits limit{broadMin,broadMax,lineMin,lineMax,firstLine,groupGap,
        uint32_t(rate*.000064+.5), uint32_t(rate*.000010+.5), uint32_t(rate*.015)};
    ScanResult result;
    const uint32_t stride = rate >= 8000000 ? 4 : rate >= 4000000 ? 2 : 1;
    const uint32_t counted = (m.samples + stride - 1) / stride;
    const uint32_t rateKey=uint32_t(rate+.5);
    if (haveThreshold && (lockedRate!=rateKey || lockedScale!=m.channels[0].millivoltsPerDivision ||
                          lockedZero!=m.channels[0].zeroCode)) { haveThreshold=false; interlace={}; }
    const bool acquiring = !haveThreshold;
    { cvbs_profile::Scope timer(cvbs_profile::Threshold);
    if (!haveThreshold) {
        std::memset(histogram,0,sizeof histogram);
        if (!scan<true,false>(frame,0,limit,result,stride)) return false;
        previousThreshold=quantile(counted,2)+8;
        lockedBlack=quantile(counted,25); lockedWhite=quantile(counted,98);
        if (lockedWhite<=lockedBlack+3) return false;
        lockedRate=rateKey; lockedScale=m.channels[0].millivoltsPerDivision; lockedZero=m.channels[0].zeroCode;
        haveThreshold=true;
    }
    }
    // Sample sync more sparsely at high rates, then refine each edge at full resolution.
    // Keep the original stride for fallback on a weak or noisy signal.
    const uint32_t syncStride = rate >= 8000000 ? stride * 2 : stride;
    { cvbs_profile::Scope timer(cvbs_profile::Sync);
    if (!scan<false,true>(frame,previousThreshold,limit,result,syncStride,true)) return false;
    // Reacquire with a complete scan if the predicted windows lose enough lines.
    if (!result.group2 || result.nlines < 200) {
        if (!scan<false,true>(frame,previousThreshold,limit,result,stride,false)) return false;
        if (!result.group2 || result.nlines < 200) {
            haveThreshold=false;
            return acquiring ? false : decodeImpl(frame,storage,size);
        }
    }
    }
    const int black=lockedBlack, white=lockedWhite;
    while (result.nlines && lines[result.nlines-1] + firstLine >= result.group2) --result.nlines;
    if (result.nlines < 200) return false;
    // Estimate timing from accepted pulse positions, not the assumed 64-us tracking period.
    uint64_t lineTotal=0; unsigned periods=0;
    for (uint32_t i=1;i<result.nlines;++i) {
        const uint32_t d=lines[i]-lines[i-1];
        if (d > limit.linePeriod*4/5 && d < limit.linePeriod*6/5) { lineTotal+=d; ++periods; }
    }
    const uint32_t field=result.group2-result.group1;
    SignalInfo info;
    if (periods<100 || field<rate*.015 || field>rate*.025) return false;
    const double lineSamples=double(lineTotal)/periods;
    const double raster=2.0*field/lineSamples;
    info.lineHz=uint32_t(rate/lineSamples+.5);
    info.fieldMilliHz=uint32_t(rate*1000/field+.5);
    // Require agreement between measured H/V rates and lines per field. This
    // distinguishes timing families without guessing PAL/NTSC/SECAM chroma.
    uint16_t pictureRaster=0;
    if (info.lineHz>=15000 && info.lineHz<=16300) {
        if (info.fieldMilliHz>=49000 && info.fieldMilliHz<=51000) {
            pictureRaster=625;
            if (raster>=624.65 && raster<=625.35) info.rasterLines=625;
        } else if (info.fieldMilliHz>=59000 && info.fieldMilliHz<=61000) {
            pictureRaster=525;
            if (raster>=524.65 && raster<=525.35) info.rasterLines=525;
        }
    }
    // Classification is additional information, not permission to show a picture.
    // Losing one broad pulse shifts the measured boundary by half a line: usable
    // sync and picture lines remain, but an exact raster label is then uncertain.
    // Still require sensible H/V timing and validate every selected picture row.
    if (!pictureRaster) return false;
    // Both boundaries should agree on alternate fields if both phases are known.
    if (!result.field2 || result.field1!=result.field2) info.field=result.field1;
    info.measured=true;
    const uint32_t offset = uint32_t(rate * 0.000012), span = uint32_t(rate * 0.000050);
    if (span < Width) return false;
    uint8_t levels[256];
    for (unsigned i=0;i<256;++i) levels[i] = uint8_t(std::clamp((int(i)-128-black)*255/(white-black),0,255));
    // Anchor rows to field timing, not the number of sync pulses detected in a capture.
    // This keeps an occasional missing pulse from stretching the whole picture.
    uint32_t selected=0;
    const uint32_t rowPeriod=uint32_t(lineSamples+.5);
    const uint32_t top=result.group1 + (pictureRaster==525 ? 17 : 20)*rowPeriod;
    const uint32_t pictureLines=pictureRaster==525 ? 225 : 275;
    uint32_t rows[Height];
    {
        for (unsigned y=0;y<Height;++y) {
            const uint32_t target=top + uint32_t(uint64_t(y)*pictureLines*rowPeriod/Height);
            while (selected+1<result.nlines &&
                   uint64_t(lines[selected])+lines[selected+1] < uint64_t(target)*2) ++selected;
            const uint32_t startLine = lines[selected];
            const uint32_t distance=startLine>target ? startLine-target : target-startLine;
            if (distance > limit.linePeriod) { haveThreshold=false; return false; }
            if (uint64_t(startLine)+offset+span >= m.samples) return false;
            rows[y]=startLine;
        }
    }
    auto render=[&](bool useColour) {
        for(unsigned y=0;y<Height;++y) {
            const uint32_t startLine=rows[y];
            if(useColour) {
                if(!cvbs_colour::row(frame,startLine,reinterpret_cast<uint16_t*>(image)+y*Width,Width,colour==ColourMode::Fast)) return false;
            } else {
                cvbs_profile::Scope timer(cvbs_profile::Mono);
                if(!monoRow(frame,startLine+offset,span,image+y*Width,levels))return false;
            }
        }
        return true;
    };
    const bool wantColour=colour!=ColourMode::Off && size>=Width*Height*2;
    info.system=cvbs_colour::prepare(frame,lines,result.nlines,pictureRaster,wantColour);
    if(wantColour && info.system!=cvbs_colour::System::Unknown) rgb=render(true);
    // A failed burst on any selected line returns the entire picture to mono.
    if(!rgb && !render(false)) return false;
    info.interlaced=interlace.update(m.sequence,pictureRaster,info.rasterLines!=0,result.field1,result.field2);
    signal=info; ready=true; return true;
}
bool decode(const scope::FrameView &frame, uint8_t *storage, size_t size,
            scope::VideoLineScratch *line, scope::VideoMixScratch *mix) {
    cvbs_colour::bind(line,mix);
    cvbs_profile::clear();
    const bool good=decodeImpl(frame,storage,size);
    if (!good) interlace={};
    return good;
}

}
