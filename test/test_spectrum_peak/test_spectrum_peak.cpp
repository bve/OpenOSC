// The FFT readout's peak (src/acquisition/spectrum_peak.cpp) on one-sided spectra of 2048 samples.
#include "openosc/acquisition/spectrum_peak.hpp"
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <unity.h>

using openosc::scope::SpectrumPeak;

namespace {
constexpr unsigned Count=2048, Bins=Count/2+1;
enum Window : unsigned { Rectangular, Hann, Hamming, Blackman };
constexpr double Pi=3.14159265358979323846;
float amplitude[Bins], scratch[Bins];
uint32_t seed=1;
double noise() { seed=seed*1664525U+1013904223U; return double(seed>>8)/double(1U<<24)-.5; }
double weight(Window w,unsigned i) {
    const double a=2*Pi*i/(Count-1); // Symmetric, as Spectrum::window.
    return w==Rectangular ? 1 : w==Hann ? .5-.5*std::cos(a) : w==Hamming ? .54-.46*std::cos(a) : .42-.5*std::cos(a)+.08*std::cos(2*a);
}
float lobe[2], packed[Count];
// x (already windowed) into the CMSIS packed layout, then amplitudes and lobe as Spectrum makes them.
void transform(Window w,const double *x) {
    double sum=0;
    float window[3][2]{};
    for (unsigned i=0;i<Count;++i) sum+=weight(w,i);
    for (unsigned k=0;k<3;++k) {
        double re=0,im=0;
        for (unsigned i=0;i<Count;++i) { const double a=2*Pi*k*i/Count; re+=weight(w,i)*std::cos(a); im-=weight(w,i)*std::sin(a); }
        window[k][0]=float(re); window[k][1]=float(im);
    }
    for (unsigned k=0;k<Bins;++k) {
        double re=0,im=0;
        for (unsigned i=0;i<Count;++i) { const double a=2*Pi*double(k)*i/Count; re+=x[i]*std::cos(a); im-=x[i]*std::sin(a); }
        if (k==0) packed[0]=float(re);
        else if (k==Count/2) packed[1]=float(re);
        else { packed[2*k]=float(re); packed[2*k+1]=float(im); }
        amplitude[k]=float(std::sqrt(re*re+im*im)*(k==0 || k==Count/2 ? 1 : 2)/sum);
    }
    SpectrumPeak::lobe(packed,window,float(sum),lobe);
}
// DC plus a sine at `bin` (fractional: between bins, phase in radians) and uniform noise of +-noiseCodes/2.
void spectrum(Window w,double dc,double sine,double bin,double noiseCodes,double phase=0) {
    static double x[Count];
    seed=1;
    for (unsigned i=0;i<Count;++i) x[i]=(dc+sine*std::sin(2*Pi*bin*i/Count+phase)+noiseCodes*noise())*weight(w,i);
    transform(w,x);
}
unsigned peak(Window w,unsigned bins=Bins,unsigned step=1) { return SpectrumPeak::find(amplitude,bins,w,Count,step,lobe,scratch); }
// What Spectrum divides bin k by after decimating by step (its CIC correction).
double response(unsigned k,unsigned step) {
    const double r=std::sin(Pi*k/Count)/(step*std::sin(Pi*k/(double(Count)*step)));
    return r*r*r*r;
}
}

void setUp() {}
void tearDown() {}

// A 1 kHz sine at 2 us/div lies inside the DC bin's lobe: its skirt in bin 1 was read as the peak.
void test_the_dc_skirt_is_no_peak() {
    spectrum(Hann,40,60,.04,1);
    TEST_ASSERT_EQUAL_UINT(0,peak(Hann));
}

// The same sine seen as a slow ramp across the record: bin 1 rises above bin 0.
void test_a_slow_ramp_is_no_peak() {
    for (unsigned w=Rectangular;w<=Blackman;++w) {
        spectrum(Window(w),0,60,.02,1);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0,peak(Window(w)),"window");
    }
}

// A large offset with a fractional cycle of drift: Hamming's sidelobes stay level far from DC.
void test_sidelobes_of_a_drifting_offset_are_no_peak() {
    for (unsigned w=Rectangular;w<=Blackman;++w) {
        spectrum(Window(w),100,100,.6,.5);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0,peak(Window(w)),"window");
    }
}

// Slow content beside an offset in every phase: in phase with the offset's spread or across it.
void test_slow_content_in_any_phase_is_no_peak() {
    for (unsigned w=Rectangular;w<=Blackman;++w)
        for (double bin : {.3,.5,.8,1.2,1.5})
            for (unsigned p=0;p<12;++p) {
                spectrum(Window(w),80,20,bin,.5,Pi*p/6);
                const unsigned k=peak(Window(w));
                if (k) TEST_ASSERT_TRUE_MESSAGE(std::fabs(k-bin)<1,"slow content read as a tone");
            }
}

// A symmetric window spreads an offset a little past its lobe: above a decimated record's low floor.
void test_an_offset_alone_over_a_low_floor_is_no_peak() {
    for (unsigned w=Rectangular;w<=Blackman;++w) {
        spectrum(Window(w),60,0,0,.002);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0,peak(Window(w)),"window");
    }
}

void test_a_sine_beside_a_large_dc() {
    for (unsigned w=Rectangular;w<=Blackman;++w) {
        spectrum(Window(w),80,10,100.3,1);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(100,peak(Window(w)),"window");
    }
}

void test_a_sine_close_to_dc() {
    spectrum(Hann,80,30,4,1);
    TEST_ASSERT_EQUAL_UINT(4,peak(Hann));
    spectrum(Blackman,80,30,5,1);
    TEST_ASSERT_EQUAL_UINT(5,peak(Blackman));
}

void test_a_weak_sine_above_the_noise() {
    spectrum(Hann,0,2,300,4);
    TEST_ASSERT_EQUAL_UINT(300,peak(Hann));
}

void test_noise_alone_is_no_peak() {
    for (unsigned w=Rectangular;w<=Blackman;++w) {
        spectrum(Window(w),20,0,0,4);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0,peak(Window(w)),"window");
    }
}

// A square wave of one to two and a half cycles a record: its harmonics are never the peak.
void test_harmonics_of_an_unresolved_fundamental_are_no_peak() {
    static double x[Count];
    for (unsigned w=Rectangular;w<=Blackman;++w)
        for (double cycles : {1.,1.7,2.,2.4}) {
            for (unsigned i=0;i<Count;++i) x[i]=(std::fmod(cycles*i/Count,1.)<.5 ? 50 : -50)*weight(Window(w),i);
            transform(Window(w),x);
            const unsigned p=peak(Window(w));
            if (p) TEST_ASSERT_TRUE_MESSAGE(std::fabs(p-cycles)<1,"a harmonic");
            if (cycles==1) TEST_ASSERT_EQUAL_UINT_MESSAGE(0,p,"unresolved");
            if (cycles>=SpectrumPeak::First[w]) TEST_ASSERT_TRUE_MESSAGE(p!=0,"the fundamental");
        }
}

// The offset's share of the lobe is not the tone's left neighbour.
void test_a_tone_at_the_first_bin_beside_dc() {
    spectrum(Hann,40,30,2,1);
    TEST_ASSERT_EQUAL_UINT(2,peak(Hann));
    spectrum(Blackman,40,30,3,1);
    TEST_ASSERT_EQUAL_UINT(3,peak(Blackman));
}

// An exact offset leaks no skirt past the lobe.
void test_a_weak_tone_near_a_large_offset() {
    for (unsigned w=Hann;w<=Blackman;++w) {
        spectrum(Window(w),80,5,6,.5);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(6,peak(Window(w)),"window");
    }
}

// Decimated by 8: 769 bins, the correction lifting noise toward the band edge.
void test_decimated_noise_is_no_peak() {
    constexpr unsigned Shown=Count*3/8+1;
    for (uint32_t s=1;s<=20;++s) {
        spectrum(Hann,0,0,0,4);
        seed=s*7919U;
        for (unsigned k=1;k<Shown;++k) amplitude[k]=float(amplitude[k]*(1+.3*noise())/response(k,8));
        TEST_ASSERT_EQUAL_UINT(0,peak(Hann,Shown,8));
    }
    spectrum(Hann,0,20,700,4);
    for (unsigned k=1;k<Shown;++k) amplitude[k]=float(amplitude[k]/response(k,8));
    TEST_ASSERT_EQUAL_UINT(700,peak(Hann,Shown,8));
}

// A tone at or next to Nyquist, in either phase: it is still the peak, within a bin (the last is left out).
void test_a_tone_at_nyquist() {
    static double x[Count];
    for (double bin : {1023.,1023.6,1024.})
        for (double phase : {0.,Pi/2,Pi/3}) {
            for (unsigned i=0;i<Count;++i) x[i]=(20*std::cos(2*Pi*bin*i/Count+phase)+5*std::sin(2*Pi*300.3*i/Count))*weight(Hann,i);
            transform(Hann,x);
            const unsigned p=peak(Hann);
            if (bin==1024. && phase==Pi/2) continue; // sin at Nyquist samples as zero.
            TEST_ASSERT_TRUE_MESSAGE(p>=1022,"the Nyquist tone");
        }
}

void test_a_sine_next_to_nyquist() {
    spectrum(Hann,0,20,1023,1);
    TEST_ASSERT_EQUAL_UINT(1023,peak(Hann));
}

void test_silence_is_no_peak() {
    spectrum(Hann,0,0,0,0);
    TEST_ASSERT_EQUAL_UINT(0,peak(Hann));
}

void test_equal_peaks_keep_the_lower_bin() {
    for (auto &a : amplitude) a=0;
    lobe[0]=lobe[1]=0;
    amplitude[0]=60;
    amplitude[100]=amplitude[600]=10;
    for (unsigned w=Rectangular;w<=Blackman;++w) {
        TEST_ASSERT_EQUAL_UINT(100,peak(Window(w)));
        TEST_ASSERT_EQUAL_UINT(100,peak(Window(w),769,16));
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_equal_peaks_keep_the_lower_bin);
    RUN_TEST(test_the_dc_skirt_is_no_peak);
    RUN_TEST(test_a_slow_ramp_is_no_peak);
    RUN_TEST(test_sidelobes_of_a_drifting_offset_are_no_peak);
    RUN_TEST(test_slow_content_in_any_phase_is_no_peak);
    RUN_TEST(test_an_offset_alone_over_a_low_floor_is_no_peak);
    RUN_TEST(test_a_sine_beside_a_large_dc);
    RUN_TEST(test_a_sine_close_to_dc);
    RUN_TEST(test_a_weak_sine_above_the_noise);
    RUN_TEST(test_noise_alone_is_no_peak);
    RUN_TEST(test_harmonics_of_an_unresolved_fundamental_are_no_peak);
    RUN_TEST(test_a_tone_at_the_first_bin_beside_dc);
    RUN_TEST(test_a_weak_tone_near_a_large_offset);
    RUN_TEST(test_decimated_noise_is_no_peak);
    RUN_TEST(test_a_tone_at_nyquist);
    RUN_TEST(test_a_sine_next_to_nyquist);
    RUN_TEST(test_silence_is_no_peak);
    return UNITY_END();
}
