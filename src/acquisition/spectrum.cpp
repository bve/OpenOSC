#include "openosc/acquisition/spectrum.hpp"
#include "openosc/acquisition/spectrum_peak.hpp"
#include <algorithm>
#include <cmath>
#include <new>
#include <type_traits>
#include "arm_math.h"

namespace openosc::scope {
namespace {
constexpr double Pi=3.14159265358979323846;
constexpr unsigned CicOrder=SpectrumPeak::CicOrder; // Plain averaging leaves alias lobes at only -13 dB.
static_assert(CicOrder == 4); // The sample loop below unrolls the four integrator stages.
double fourthPower(double v) { const double squared=v*v; return squared*squared; }
// The CIC correction visits contiguous bins. Generate sin(k * angle) using the
// recurrence in double precision; the amplitude array ultimately stores floats.
class BinSine {
public:
    explicit BinSine(double angle) : factor_(2*std::cos(angle)), current_(std::sin(angle)) {}
    double next() {
        const double value=current_;
        current_=factor_*current_-previous_;
        previous_=value;
        return value;
    }
private:
    double factor_, current_, previous_=0;
};
template <typename Word>
__attribute__((noinline)) bool decimate(SpectrumStorage::Work &w,const FrameView &frame,Channel channel,
                                       unsigned count,unsigned step,float &sum) {
    // Unsigned integrator and comb wraps cancel in the final signed result.
    Word integrators[CicOrder]={},delays[CicOrder]={};
    const auto push=[&](int32_t sample) __attribute__((always_inline)) {
        integrators[0]+=Word(sample);
        integrators[1]+=integrators[0];
        integrators[2]+=integrators[1];
        integrators[3]+=integrators[2];
    };
    const auto pull=[&]() {
        Word value=integrators[CicOrder-1];
        for (unsigned n=0;n<CicOrder;++n) { const Word input=value; value-=delays[n]; delays[n]=input; }
        return std::make_signed_t<Word>(value);
    };
    int16_t initialCode;
    if (!frame.signedCode(channel,0,initialCode)) return false;
    // Settle on the first sample so the record starts without a filter transient.
    for (unsigned n=0;n<CicOrder;++n) {
        for (unsigned j=0;j<step;++j) push(initialCode);
        pull();
    }
    auto reader=frame.cursor(channel);
    const double gain=fourthPower(step);
    const uint32_t quadratic=step*(step+1)/2, cubic=quadratic*(step+2)/3;
    const auto pushBlock=[&]() __attribute__((always_inline)) {
        if constexpr (sizeof(Word)==sizeof(uint32_t)) return reader.run(step,push)==step;
        else {
            // Accumulate from zero for this block. The first three stages fit in signed
            // 32 bits: the largest magnitude is 128 * C(step+2, 3), with step <= 256.
            constexpr uint32_t maxStep=FrameMetadata::MaximumRing/SpectrumStorage::Capacity;
            static_assert(int64_t(128)*maxStep*(maxStep+1)*(maxStep+2)/6 <= INT32_MAX);
            int32_t first=0, second=0, third=0;
            int64_t fourth=0;
            if (reader.run(step,[&](int16_t sample) __attribute__((always_inline)) {
                    first+=sample;
                    second+=first;
                    third+=second;
                    fourth+=third;
                })!=step) return false;
            // Advance the previous block's state with zero input, then add this block's
            // contribution. Update in descending order so each term sees the old state.
            integrators[3]+=Word(fourth)+step*integrators[2]+quadratic*integrators[1]+cubic*integrators[0];
            integrators[2]+=Word(third)+step*integrators[1]+quadratic*integrators[0];
            integrators[1]+=Word(second)+step*integrators[0];
            integrators[0]+=Word(first);
            return true;
        }
    };
    for (unsigned i=0;i<count;++i) {
        if (!pushBlock()) return false;
        w.real[i]=float(double(pull())/gain);
        sum+=w.real[i];
    }
    return true;
}
}
void Spectrum::window(SpectrumStorage &s,unsigned count,SpectrumWindow type) {
    if (s.windowCount==count && s.cachedWindow==type) return;
    s.windowCount=count; s.cachedWindow=type; s.weightSum=0;
    for (unsigned i=0;i<count;++i) {
        const double angle=2*Pi*i/(count-1);
        const float weight=type==SpectrumWindow::Rectangular ? 1 : type==SpectrumWindow::Hann ? .5-.5*std::cos(angle) :
            type==SpectrumWindow::Hamming ? .54-.46*std::cos(angle) : .42-.5*std::cos(angle)+.08*std::cos(2*angle);
        s.weights[i]=weight; s.weightSum+=weight;
    }
    for (unsigned k=0;k<3;++k) { // Rotating by e^(-2 pi i k/count) a sample.
        const double c=std::cos(2*Pi*k/count),d=-std::sin(2*Pi*k/count);
        double re=0,im=0,zr=1,zi=0;
        for (unsigned i=0;i<count;++i) {
            re+=s.weights[i]*zr; im+=s.weights[i]*zi;
            const double t=zr*c-zi*d; zi=zr*d+zi*c; zr=t;
        }
        s.windowBins[k][0]=float(re); s.windowBins[k][1]=float(im);
    }
}
// CMSIS-DSP real FFT (v1.14.4, the algorithm family the factory firmware links): the packed
// output keeps DC in [0], Nyquist in [1], then re/im pairs of bins 1..count/2-1.
bool Spectrum::transform(SpectrumStorage::Work &w,unsigned count) {
    arm_rfft_fast_instance_f32 instance;
    if (arm_rfft_fast_init_f32(&instance,uint16_t(count))!=ARM_MATH_SUCCESS) return false;
    arm_rfft_fast_f32(&instance,w.real,w.imaginary,0);
    return true;
}
bool Spectrum::calculate(SpectrumStorage &s,const FrameView &frame,const SpectrumOptions &options) {
    s.result={};
    const auto &metadata=frame.metadata();
    if (!frame.valid() || !options.valid() || !metadata.channels[options.channel].enabled) return false;
    unsigned count=SpectrumStorage::Capacity;
    while (count>metadata.samples) count>>=1;
    if (count<SpectrumStorage::MinimumCount) return false;
    window(s,count,options.window);
    // Spanning the whole record gives the resolution its time window allows; the
    // CIC filter keeps content above the reduced Nyquist from folding back.
    const unsigned step=options.fullRate ? 1 : metadata.samples/count;
    uint32_t first=0;
    if (options.fullRate) {
        const uint32_t lastStart=metadata.samples-count;
        if (metadata.rolling) first=lastStart;
        else {
            const uint32_t center=metadata.triggered ? metadata.triggerIndex :
                metadata.pretriggerKnown ? metadata.pretrigger : metadata.samples/2;
            first=std::min(center-std::min<uint32_t>(center,count/2),lastStart);
        }
    }
    float sum=0;
    auto &w=*new (s.work) SpectrumStorage::Work;
    if (step==1) {
        auto reader=frame.cursor(Channel(options.channel),first);
        unsigned i=0;
        if (reader.run(count,[&](int16_t sample) { w.real[i++]=sample; sum+=sample; })!=count) return false;
    } else {
        const auto channel=Channel(options.channel);
        // Four cascaded boxcars have nonnegative weights summing to step^4. With codes in
        // [-128, 127], step <= 64 fits the final signed 32-bit result. Deeper records need 64 bits.
        constexpr unsigned MaxStep32=64;
        if (!(step<=MaxStep32 ? decimate<uint32_t>(w,frame,channel,count,step,sum)
                             : decimate<uint64_t>(w,frame,channel,count,step,sum))) return false;
    }
    const auto &channel=metadata.channels[options.channel];
    const float offset=options.removeDc ? sum/count : channel.calibrated ? channel.zeroCode : 0;
    for (unsigned i=0;i<count;++i) w.real[i]=(w.real[i]-offset)*s.weights[i];
    if (!transform(w,count)) return false;
    auto &r=s.result;
    // Near the reduced Nyquist the filter cannot separate aliases, so that band is not shown.
    r.first=first; r.count=count; r.decimation=step;
    r.bins=(step>1 ? count*3/8 : count/2)+1; r.binHz=metadata.samplesPerSecond.value()/(count*step);
    // Magnitudes of bins 1..: count/2-1 complex pairs at most, inside the packed output.
    const float *packed=w.imaginary;
    float lobe[2];
    SpectrumPeak::lobe(packed,s.windowBins,s.weightSum,lobe);
    s.amplitude[0]=std::abs(packed[0]);
    const unsigned pairs=std::min(r.bins,count/2)-1;
    arm_cmplx_mag_f32(packed+2,s.amplitude+1,pairs);
    if (r.bins>count/2) s.amplitude[count/2]=std::abs(packed[1]);
    if (step>1) {
        BinSine signal(Pi/count), reduced(Pi/(count*step));
        // Response of the decimation filter, used to undo the attenuation in its passband.
        const float factor=2/s.weightSum;
        for (unsigned k=1;k<r.bins;++k) {
            const double response=fourthPower(signal.next()/(step*reduced.next()));
            s.amplitude[k]=(s.amplitude[k]*factor)/float(response);
        }
        s.amplitude[0]*=1/s.weightSum;
    } else {
        for (unsigned k=0;k<r.bins;++k)
            s.amplitude[k]*=(k==0 || k==count/2 ? 1 : 2)/s.weightSum;
    }
    for (unsigned k=0;k<r.bins;++k) r.maximum=std::max(r.maximum,s.amplitude[k]);
    const unsigned lobeEnd=SpectrumPeak::First[unsigned(options.window)];
    r.peakBin=SpectrumPeak::find(s.amplitude,r.bins,unsigned(options.window),count,step,lobe,w.real); // real: the spent input.
    r.peakCodes=r.peakBin ? s.amplitude[r.peakBin] : 0;
    r.hasPeak=r.peakBin!=0;
    double bin=r.peakBin;
    if (r.hasPeak && r.peakBin+1<r.bins) {
        const double a=std::log(std::max(r.peakBin==lobeEnd ? lobe[lobeEnd-2] : s.amplitude[r.peakBin-1],1e-12f));
        const double b=std::log(std::max(s.amplitude[r.peakBin],1e-12f));
        const double c=std::log(std::max(s.amplitude[r.peakBin+1],1e-12f));
        const double divisor=a-2*b+c;
        if (std::abs(divisor)>1e-12) bin+=std::clamp(.5*(a-c)/divisor,-.5,.5);
    }
    r.peakHz=bin*r.binHz; r.valid=true;
    return true;
}
} // namespace openosc::scope
