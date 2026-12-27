#include "openosc/ui/scope/cvbs_colour.hpp"
#include "openosc/platform/dma_memory.hpp"
#include "openosc/ui/scope/cvbs_profile.hpp"
#include <algorithm>
#if OPENOSC_CVBS_PROFILE
namespace openosc::plot::cvbs_profile { OPENOSC_DMA_DATA Counter counters[Count]{}; }
#endif
#include <cmath>
#include <cstdint>
#include <cstring>
namespace openosc::plot::cvbs_colour {
namespace {
constexpr double Pi=3.14159265358979323846, Turn=2*Pi;
constexpr unsigned MaxLine=2048, Taps=25, Half=Taps/2, Table=1024;
constexpr int Q=16384;
struct State {
scope::VideoLineScratch *line=nullptr;
scope::VideoMixScratch *mix=nullptr;
uint32_t rateKey=0, step=0, first=0, extent=0;
unsigned width=0,fastTaps=9;
bool ntsc=false;
int gain=0,blackQ=0;
unsigned length=0, burstFirst=0, burstEnd=0;
double rate=0, frequency=0, centre=0;
float black=0, span=0;
};
OPENOSC_DMA_DATA State state{};
int sinq(uint32_t phase) { return state.line->sine[phase>>22]; }
int cosq(uint32_t phase) { return state.line->sine[((phase>>22)+Table/4)&(Table-1)]; }
uint32_t phaseWord(double turns) {
    turns-=std::floor(turns); return uint32_t(turns*4294967296.0);
}
double wrap(double angle) { return std::atan2(std::sin(angle),std::cos(angle)); }
void coefficients(int16_t *dst, double cutoff, unsigned taps=Taps) {
    double temp[Taps], sum=0;
    for(unsigned i=0;i<taps;++i) {
        int x=int(i)-int(taps/2);
        temp[i]=(x ? std::sin(Turn*cutoff*x)/(Pi*x) : 2*cutoff)*(.54-.46*std::cos(Turn*i/(taps-1)));
        sum+=temp[i];
    }
    int total=0;
    for(unsigned i=0;i<taps;++i) { dst[i]=int16_t(std::lround(temp[i]/sum*Q)); total+=dst[i]; }
    dst[taps/2]+=int16_t(Q-total);
}
// One capture reader for full rows and burst windows. Keeping this out of line
// avoids copying the bank/ring/correction machinery into every colour kernel.
__attribute__((noinline, optimize("O3")))
bool readWindow(const scope::FrameView &frame,uint32_t start,unsigned first,unsigned end) {
    if(end>MaxLine || first>end || uint64_t(start)+end>frame.metadata().samples)return false;
    auto cursor=frame.cursor(scope::Channel::Ch1,start+first);unsigned n=first;
    return cursor.run(end-first,[&](int16_t v){state.line->samples[n++]=v;})==end-first;
}
bool readBurst(const scope::FrameView &frame,uint32_t start) {
    return readWindow(frame,start,state.burstFirst,state.burstEnd);
}
struct Burst { double phase=0, amplitude=0; };
Burst burst(bool identify=false) {
    cvbs_profile::Scope timer(cvbs_profile::Burst);
    int sum=0; for(unsigned j=state.burstFirst;j<state.burstEnd;++j) sum+=state.line->samples[j];
    const int n=int(state.burstEnd-state.burstFirst), mean=sum/n;
    int64_t re=0,im=0,energy=0; uint32_t phase=state.step*state.burstFirst;
    for(unsigned j=state.burstFirst;j<state.burstEnd;++j,phase+=state.step) {
        int value=state.line->samples[j]-mean; re+=value*cosq(phase); im-=value*sinq(phase);
        energy+=value*value;
    }
    double r=double(re)/Q*2/n, i=double(im)/Q*2/n;
    const double power=r*r+i*i;
    // Purity is evidence for identifying a system, not a veto on every row.
    // One impulse can dominate this short window while leaving its carrier
    // phase usable. Rendering still checks carrier amplitude and phase below.
    if (identify && power*n < 1.1*energy) return {};
    return {std::atan2(i,r),std::sqrt(power)};
}
int clipped(int value) { return std::clamp(value,0,255); }
}
System prepare(const scope::FrameView &frame,const uint32_t *lines,unsigned count,
               uint16_t raster,bool render) {
    if(raster!=625 && raster!=525)return System::Unknown;
    state.ntsc=raster==525;
    const double nominal=state.ntsc ? 3579545.454545 : 4433618.75;
    const double period=state.ntsc ? 1001.0/15750000 : 64e-6;
    if(!state.line || !state.mix)return System::Unknown;
    state.rate=frame.metadata().samplesPerSecond.value();
    if(state.rate<12000000 || state.rate>30000000 || count<20) return System::Unknown;
    { cvbs_profile::Scope timer(cvbs_profile::Coefficients);
    if(state.rateKey!=uint32_t(state.rate+.5)) {
        state.rateKey=uint32_t(state.rate+.5);
        for(unsigned i=0;i<Table;++i) state.line->sine[i]=int16_t(std::lround(Q*std::sin(Turn*i/Table)));
        coefficients(state.line->luma,2.6e6/state.rate); coefficients(state.line->chroma,.8e6/state.rate);
        // Preserve roughly the same filter duration as the sample rate changes.
        state.fastTaps=std::min<unsigned>(25,2*unsigned(state.rate*4/12500000+.5)+1);
        coefficients(state.line->fastLuma,2.6e6/state.rate,state.fastTaps);
        coefficients(state.line->fastChroma,.8e6/state.rate,state.fastTaps);
        state.first=uint32_t(state.rate*12e-6);state.extent=uint32_t(state.rate*50e-6);
        state.width=0;
    }
    }
    state.length=unsigned(state.rate*period+.5);
    state.burstFirst=unsigned(state.rate*(state.ntsc ? 5.6e-6 : 5.8e-6)+.5);
    state.burstEnd=unsigned(state.rate*7.7e-6+.5);
    if(state.length>MaxLine) return System::Unknown;
    // Sixteen consecutive lines: bounded burst-only search, including same-parity
    // pairs for carrier recovery. Adjacent pairs must match the selected system:
    // swinging +/-45-degree PAL burst, or fixed-phase NTSC burst.
    { cvbs_profile::Scope timer(cvbs_profile::Carrier);
    constexpr unsigned N=16; double phases[N], amplitudes[N];
    state.frequency=nominal;
    for(unsigned iteration=0;iteration<3;++iteration) {
        state.step=phaseWord(state.frequency/state.rate);
        for(unsigned i=0;i<N;++i) {
            if(!readBurst(frame,lines[i])) return System::Unknown;
            auto b=burst(true); amplitudes[i]=b.amplitude;
            phases[i]=wrap(b.phase-Turn*state.frequency*lines[i]/state.rate);
        }
        if(iteration<2) {
            double corrections[N];unsigned n=0;
            for(unsigned i=2;i<N;++i) {
                double delta=(lines[i]-lines[i-2])/state.rate;
                if(std::abs(delta-2*period)<2e-6 && amplitudes[i]>3 && amplitudes[i-2]>3)
                    corrections[n++]=wrap(phases[i]-phases[i-2])/(Turn*delta);
            }
            if(n<8) return System::Unknown;
            std::sort(corrections,corrections+n); state.frequency+=corrections[n/2];
            if(std::abs(state.frequency-nominal)>12000) return System::Unknown;
        }
    }
    double real=0,imag=0;unsigned pairs=0;
    const double swing=state.ntsc ? 0 : Pi/2;
    for(unsigned i=0;i<N;++i) {
        // A single damaged burst must not discard an otherwise coherent field.
        // Still require twelve valid neighbouring pairs out of fifteen.
        if(amplitudes[i]<3) continue;
        real+=std::cos(phases[i]);imag+=std::sin(phases[i]);
        if(i && amplitudes[i-1]>=3 && std::abs((lines[i]-lines[i-1])/state.rate-period)<1e-6 &&
           std::abs(std::abs(wrap(phases[i]-phases[i-1]))-swing)<.35) ++pairs;
    }
    if(pairs<12) return System::Unknown;
    if(!render) return state.ntsc ? System::Ntsc : System::Pal;
    // Refine across the field: PAL uses the fourth power to remove its
    // +/-45 degree burst swing; NTSC needs no phase multiplication. Unwrap these phases and regress against sample time. Only
    // short burst windows are read, not full lines or the whole capture.
    constexpr unsigned Probes=64;
    const unsigned multiplier=state.ntsc ? 1 : 4;
    double sx=0,sy=0,sxx=0,sxy=0,unwrapped=0,previous=0;
    for(unsigned k=0;k<Probes;++k) {
        unsigned i=k*(count-1)/(Probes-1);
        if(!readBurst(frame,lines[i]))return System::Unknown;
        auto b=burst();if(b.amplitude<3)return System::Unknown;
        double angle=wrap(multiplier*(b.phase-Turn*state.frequency*lines[i]/state.rate));
        if(k)unwrapped+=wrap(angle-previous);else unwrapped=angle;
        previous=angle;double x=(lines[i]-lines[0])/state.rate;
        sx+=x;sy+=unwrapped;sxx+=x*x;sxy+=x*unwrapped;
    }
    state.frequency+=(Probes*sxy-sx*sy)/(Probes*sxx-sx*sx)/(multiplier*Turn);
    if(std::abs(state.frequency-nominal)>12000) return System::Unknown;
    state.step=phaseWord(state.frequency/state.rate);
    real=imag=0;
    for(unsigned k=0;k<N;++k) {
        if(!readBurst(frame,lines[k]))return System::Unknown;
        auto b=burst();double phase=wrap(b.phase-Turn*state.frequency*lines[k]/state.rate);
        real+=std::cos(phase);imag+=std::sin(phase);
    }
    state.centre=std::atan2(imag,real);
    }
    cvbs_profile::Scope levelTimer(cvbs_profile::Levels);
    // Use physical blank-to-sync excursion, not image percentiles, for colour.
    // Spread level estimates through the field; the early vertical-blanking
    // lines can have a different pedestal on real cameras. Median rejects spikes.
    // These medians are ADC codes; keep integer sorting until the half-code average.
    int16_t blanks[16], tips[16];
    for(unsigned i=0;i<16;++i) {
        unsigned n=(i+1)*(count-1)/17;
        unsigned b0=unsigned(state.rate*(state.ntsc ? 8.3e-6 : 9.4e-6));
        unsigned b1=unsigned(state.rate*(state.ntsc ? 8.8e-6 : 10.4e-6));
        unsigned s0=unsigned(state.rate*1e-6),s1=unsigned(state.rate*3.5e-6);
        if(uint64_t(lines[n])+b1>frame.metadata().samples)return System::Unknown;
        if(!readWindow(frame,lines[n],b0,b1))return System::Unknown;
        std::sort(state.line->samples+b0,state.line->samples+b1);blanks[i]=state.line->samples[(b0+b1)/2];
        if(!readWindow(frame,lines[n],s0,s1))return System::Unknown;
        std::sort(state.line->samples+s0,state.line->samples+s1);tips[i]=state.line->samples[(s0+s1)/2];
    }
    std::sort(blanks,blanks+16);std::sort(tips,tips+16);
    state.black=(blanks[7]+blanks[8])*.5f;
    state.span=(state.black-(tips[7]+tips[8])*.5f)*(state.ntsc ? 2.5f : 7.0f/3);
    // NTSC-M: sync is 40 IRE, white 100 IRE, black setup 7.5 IRE. This
    // cannot be inferred from burst; NTSC-J (zero setup) needs a future control.
    if(state.ntsc) { state.black+=state.span*.075f;state.span*=.925f; }
    if(state.span<=12)return System::Unknown;
    state.gain=int(std::lround(255*4096/state.span));
    state.blackQ=int(std::lround(state.black*Q));
    return state.ntsc ? System::Ntsc : System::Pal;
}
// Common row validation and burst-referenced phase recovery for HQ and Fast.
__attribute__((noinline))
bool rowPhase(const scope::FrameView &frame,uint32_t start,uint32_t &phase,int &sign) {
    { cvbs_profile::Scope timer(cvbs_profile::Read);
      if(!readWindow(frame,start,0,state.length)) return false; }
    const auto b=burst();
    if(b.amplitude<3) return false;
    double global=wrap(b.phase-Turn*state.frequency*start/state.rate);
    double delta=wrap(global-state.centre);
    if(std::abs(std::abs(delta)-(state.ntsc ? 0 : Pi/4))>.45) return false;
    sign=state.ntsc ? 1 : (delta<0 ? 1 : -1);
    const double base=b.phase-(state.ntsc ? Pi : Pi-sign*Pi/4);
    phase=phaseWord(base/Turn);
    return true;
}
// Load via memcpy to avoid alignment and aliasing assumptions. ARM emits LDR;
// Cortex-M7 supports these unaligned reads from normal DTCM, not device memory.
inline uint32_t pair(const int16_t *p) { uint32_t v;std::memcpy(&v,p,4);return v; }
inline int dot2(uint32_t a,uint32_t b,int sum) {
#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
    asm("smlad %0, %1, %2, %0" : "+r"(sum) : "r"(a),"r"(b));
    return sum;
#else
    return sum+int(int16_t(a))*int(int16_t(b))+int(int16_t(a>>16))*int(int16_t(b>>16));
#endif
}
__attribute__((noinline, optimize("O3")))
bool renderRow(uint16_t *dest,unsigned width,uint32_t phase,int sign,bool fast) {
    auto &scratch=*state.line;auto &mixed=*state.mix;
    const unsigned taps=fast ? state.fastTaps : Taps,half=taps/2;
    const int16_t *cy=fast ? scratch.fastLuma : scratch.luma;
    const int16_t *cc=fast ? scratch.fastChroma : scratch.chroma;
    if(width>256)return false;
    if(state.width!=width) {
        for(unsigned x=0;x<width;++x) {
            const unsigned at=state.first+uint64_t(x)*state.extent/width;
            if(at<Half || at+Half>=state.length)return false;
            scratch.columns[x]=uint16_t(at);
        }
        state.width=width;
    }
    { cvbs_profile::Scope timer(cvbs_profile::Mix);
      // Only mix samples which a displayed pixel's FIR will consume.
      const unsigned begin=scratch.columns[0]-half,end=scratch.columns[width-1]+half+1;
      phase+=begin*state.step;
      for(unsigned j=begin;j<end;++j,phase+=state.step) {
          mixed.u[j]=int16_t((int(scratch.samples[j])*cosq(phase))/512);
          mixed.v[j]=int16_t((-int(scratch.samples[j])*sinq(phase)*sign)/512);
      }
    }
    cvbs_profile::Scope filterTimer(cvbs_profile::FilterRgb);
    const int gain=state.gain,blackQ=state.blackQ;
    for(unsigned x=0;x<width;++x) {
        const unsigned at=scratch.columns[x]-half;
        int y=0,u=0,v=0;
        // Two signed 16-bit products per instruction. All accumulators fit int32:
        // ADC <=128, Q4 mixed <=4096, coefficient L1 sum <32768.
        for(unsigned k=0;k+1<taps;k+=2) {
            const auto c=pair(cc+k);
            y=dot2(pair(scratch.samples+at+k),pair(cy+k),y);
            u=dot2(pair(mixed.u+at+k),c,u);
            v=dot2(pair(mixed.v+at+k),c,v);
        }
        y+=scratch.samples[at+taps-1]*cy[taps-1];
        u+=mixed.u[at+taps-1]*cc[taps-1];v+=mixed.v[at+taps-1]*cc[taps-1];
        y=(y-blackQ)/1024;u/=Q;v/=Q;
        const int r=y+(v*4671)/4096,g=y-(u*1614+v*2379)/4096,b=y+(u*8309)/4096;
        const int R=clipped(int(int64_t(r)*gain/65536)),G=clipped(int(int64_t(g)*gain/65536)),B=clipped(int(int64_t(b)*gain/65536));
        dest[x]=uint16_t((R>>3)<<11 | (G>>2)<<5 | (B>>3));
    }
    return true;
}
bool row(const scope::FrameView &frame,uint32_t start,uint16_t *dest,unsigned width,bool fast) {
    uint32_t phase;int sign;
    if(!dest || !width || !rowPhase(frame,start,phase,sign))return false;
    return renderRow(dest,width,phase,sign,fast);
}
void invalidate(){state.rateKey=0;}
void bind(scope::VideoLineScratch *line,scope::VideoMixScratch *mix) {
#ifndef __arm__
    // Standalone host replay owns scratch. Hardware borrows exclusively from Model.
    static scope::VideoLineScratch hostLine;
    static scope::VideoMixScratch hostMix;
    if(!line)line=&hostLine;
    if(!mix)mix=&hostMix;
#endif
    if(state.line!=line || state.mix!=mix)invalidate();
    state.line=line;state.mix=mix;
}
}
