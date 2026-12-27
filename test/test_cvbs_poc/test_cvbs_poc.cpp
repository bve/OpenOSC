// Host-side CVBS decoder checks. Pulse positions and widths follow the PAL
// synthetic video-trigger fixture; picture content is an added test pattern.
#include "openosc/ui/scope/cvbs_poc.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <unity.h>
#include "openosc/acquisition/spectrum.hpp"
#include <new>
#include <cstring>
#include <cstdio>

using namespace openosc;
using namespace openosc::scope;
namespace cvbs = openosc::plot::cvbs_poc;
using ColourSystem = openosc::plot::cvbs_colour::System;

namespace {
constexpr uint32_t Rate = 10000000, Count = 512 * 1024;
struct Standard { double line; unsigned lines; };
constexpr Standard Pal{64e-6,625}, Ntsc{1001.0/15750000,525};

// Two vertical sync groups per frame, including equalising pulses; image is
// three broad vertical grey bars. Time is absolute so captures can start at
// any phase, including halfway through a broad pulse.
std::vector<uint16_t> capture(double start, uint32_t count = Count, Standard standard=Pal,
                              uint32_t rate=Rate, bool omitLine=false) {
    const double Line=standard.line, Frame=standard.lines*Line;
    std::vector<uint16_t> data(count);
    for (uint32_t i=0; i<count; ++i) {
        const double t=start+double(i)/rate;
        const double line=std::fmod(t,Line)/Line;
        const int8_t v = line < .19 ? -10 : line < .46 ? 0 : line < .72 ? 30 : 60;
        data[i]=uint8_t(v);
    }
    auto pulse = [&](double at, double width) {
        const int64_t a=std::max<int64_t>(0, std::ceil((at-start)*rate));
        const int64_t b=std::min<int64_t>(count, std::ceil((at+width-start)*rate));
        if (a<b) std::fill(data.begin()+a,data.begin()+b,uint8_t(-60));
    };
    for (int f=-1; f<6; ++f) {
        const double origin=f*Frame;
        auto add=[&](double from,double to,double step,double width) {
            for(double l=from;l<=to+1e-9;l+=step) pulse(origin+(l-1)*Line,width);
        };
        // Pulse schedules from test_video_trigger. Broad pulses are 27.3 us;
        // equalising pulses 2.35 us, horizontal sync 4.7 us.
        if (standard.lines!=525) {
            add(1,3,.5,27.3e-6); add(3.5,5.5,.5,2.35e-6);
            if (omitLine) { add(6,99,1,4.7e-6); add(101,310,1,4.7e-6); }
            else add(6,310,1,4.7e-6);
            add(311,313,.5,2.35e-6); add(313.5,315.5,.5,27.3e-6);
            add(316,318,.5,2.35e-6); add(319,623,1,4.7e-6); add(623.5,625.5,.5,2.35e-6);
        } else {
            add(1,3.5,.5,2.35e-6); add(4,6.5,.5,27.3e-6); add(7,9.5,.5,2.35e-6);
            add(10,263,1,4.7e-6); add(263.5,266,.5,2.35e-6);
            add(266.5,269,.5,27.3e-6); add(269.5,272,.5,2.35e-6); add(273,525,1,4.7e-6);
        }
    }
    return data;
}
FrameView view(const std::vector<uint16_t> &data, bool channel=true, uint32_t rate=Rate, uint32_t sequence=0) {
    FrameMetadata m;
    m.sequence=sequence;
    m.samples=m.ring=data.size(); m.layout=Layout::Linear;
    m.samplesPerSecond={rate,1}; m.channels[0].enabled=channel;
    m.channels[1].enabled=false;
    const uint16_t *banks[4]{data.data()};
    return FrameView(m,banks,data.size());
}
std::vector<uint8_t> image(cvbs::Width*cvbs::Height);
}
void setUp() { cvbs::colourMode(cvbs::ColourMode::Off); cvbs::reset(); }
void tearDown() {}

void test_pal_picture_and_measured_rates() {
    const auto samples=capture(.001);
    TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
    TEST_ASSERT_TRUE(cvbs::valid());
    const auto &info=cvbs::signalInfo();
    TEST_ASSERT_TRUE(info.measured);
    TEST_ASSERT_UINT32_WITHIN(10,15625,info.lineHz);
    TEST_ASSERT_UINT32_WITHIN(2,50000,info.fieldMilliHz);
    TEST_ASSERT_EQUAL(625,info.rasterLines);
    TEST_ASSERT_EQUAL(2,info.field);
    // Sample well inside each bar; we don't require exact renderer pixels.
    for(unsigned y : {10u,70u,130u}) {
        const auto *row=&image[y*cvbs::Width];
        TEST_ASSERT_TRUE(row[40]+30 < row[120]);
        TEST_ASSERT_TRUE(row[120]+30 < row[220]);
    }
}
void test_loss_and_recovery() {
    const auto samples=capture(.001);
    const auto blank=std::vector<uint16_t>(Count,uint8_t(0));
    TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
    TEST_ASSERT_FALSE(cvbs::decode(view(blank),image.data(),image.size()));
    TEST_ASSERT_FALSE(cvbs::valid());
    TEST_ASSERT_FALSE(cvbs::signalInfo().measured);
    TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
    TEST_ASSERT_TRUE(cvbs::signalInfo().measured);
}
void test_input_guards() {
    const auto samples=capture(.001);
    TEST_ASSERT_FALSE(cvbs::decode(view(samples),nullptr,image.size()));
    TEST_ASSERT_FALSE(cvbs::decode(view(samples),image.data(),image.size()-1));
    TEST_ASSERT_FALSE(cvbs::decode(view(samples,false),image.data(),image.size()));
    const auto shortCapture=capture(.001,30000);
    TEST_ASSERT_FALSE(cvbs::decode(view(shortCapture),image.data(),image.size()));
}
void test_capture_phase_and_banked_wrap() {
    // Captures include ordinary line periods and cuts through vertical sync.
    for (double phase : {.001, .013, .02001, .02008, .039}) {
        cvbs::reset();
        const auto samples=capture(phase);
        TEST_ASSERT_TRUE_MESSAGE(cvbs::decode(view(samples),image.data(),image.size()), "linear phase");
        TEST_ASSERT_UINT32_WITHIN(10,15625,cvbs::signalInfo().lineHz);
        TEST_ASSERT_TRUE(cvbs::signalInfo().measured);
        // Partial first groups must not bias the measured field period.
        TEST_ASSERT_UINT32_WITHIN(2,50000,cvbs::signalInfo().fieldMilliHz);
        const auto expected=image;
        // Model the physical four-lane capture with a non-zero origin and wrap.
        constexpr uint32_t origin=12344;
        std::vector<uint16_t> lanes[4];
        for (auto &lane:lanes) lane.resize(Count/4);
        for (uint32_t i=0;i<Count;++i) {
            const uint32_t position=(origin+i)%Count;
            lanes[position&3][position>>2]=samples[i];
        }
        FrameMetadata m; m.samples=m.ring=Count; m.origin=origin;
        m.layout=Layout::FourBanks; m.samplesPerSecond={Rate,1}; m.channels[1].enabled=false;
        const uint16_t *banks[4]{lanes[0].data(),lanes[1].data(),lanes[2].data(),lanes[3].data()};
        const FrameView frame(m,banks,Count/4);
        cvbs::reset();
        TEST_ASSERT_TRUE_MESSAGE(cvbs::decode(frame,image.data(),image.size()), "banked phase");
        TEST_ASSERT_UINT32_WITHIN(10,15625,cvbs::signalInfo().lineHz);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(expected.data(),image.data(),image.size());
    }
}
void test_both_standards_partial_sync_parity_and_rates() {
    for (auto standard : {Pal,Ntsc}) {
        const double first=standard.lines==625 ? 0 : 3*standard.line;
        const double field=standard.lines*standard.line/2;
        for(uint32_t rate : {6250000u,10000000u,12500000u}) {
            // Cut inside broad pulses and between them. A partial group is
            // ignored; the next full group is field 2 (or 1 in the other half).
            for(unsigned half=0;half<2;++half) {
                for(double into : {.2,.45,.7,1.2,1.45,1.7,2.2}) {
                    cvbs::reset();
                    const auto samples=capture(first+half*field+into*standard.line,Count,standard,rate);
                    TEST_ASSERT_TRUE(cvbs::decode(view(samples,true,rate),image.data(),image.size()));
                    const auto &info=cvbs::signalInfo();
                    TEST_ASSERT_EQUAL(standard.lines,info.rasterLines);
                    TEST_ASSERT_EQUAL(half ? 1 : 2,info.field);
                    TEST_ASSERT_UINT32_WITHIN(2,uint32_t(1000/field+.5),info.fieldMilliHz);
                    TEST_ASSERT_UINT32_WITHIN(3,uint32_t(1/standard.line+.5),info.lineHz);
                }
            }
        }
    }
}
void test_525_picture_and_live_standard_change() {
    for (auto standard : {Pal,Ntsc,Pal}) {
        const auto samples=capture(.001,Count,standard);
        // Do not reset: verify a newly connected standard replaces old metadata.
        TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
        TEST_ASSERT_EQUAL(standard.lines,cvbs::signalInfo().rasterLines);
        for(unsigned y : {10u,70u,130u}) {
            const auto *row=&image[y*cvbs::Width];
            TEST_ASSERT_TRUE(row[40]+30 < row[120]);
            TEST_ASSERT_TRUE(row[120]+30 < row[220]);
        }
    }
}
void test_nonstandard_timing_is_not_identified() {
    const auto clean=capture(.001);
    for(unsigned seq=1;seq<=3;++seq)
        TEST_ASSERT_TRUE(cvbs::decode(view(clean,true,Rate,seq),image.data(),image.size()));
    TEST_ASSERT_TRUE(cvbs::signalInfo().interlaced);
    // A regular 312-line progressive-style cadence must not be labelled 625.
    std::vector<uint16_t> samples(Count,uint8_t(30));
    for(uint32_t start=0;start+640<Count;start+=640) {
        const unsigned line=(start/640)%312;
        std::fill_n(samples.begin()+start,47,uint8_t(-60));
        std::fill(samples.begin()+start+47,samples.begin()+start+120,uint8_t(-10));
        if(line<3) {
            std::fill_n(samples.begin()+start,273,uint8_t(-60));
            std::fill_n(samples.begin()+start+320,273,uint8_t(-60));
        }
    }
    // A roughly compatible picture may be shown, but no 625-line claim is made.
    for(unsigned seq=4;seq<=11;++seq)
        cvbs::decode(view(samples,true,Rate,seq),image.data(),image.size());
    TEST_ASSERT_EQUAL(0,cvbs::signalInfo().rasterLines);
    TEST_ASSERT_FALSE(cvbs::signalInfo().interlaced);
}
void test_damaged_vertical_boundary_keeps_usable_picture() {
    for (auto standard : {Pal,Ntsc}) {
        const double first=standard.lines==625 ? 0 : 3*standard.line;
        const double field=standard.lines*standard.line/2;
        for (unsigned boundary : {1u,2u}) for (bool notch : {false,true}) {
            cvbs::reset();
            auto samples=capture(.001,Count,standard);
            const uint32_t start=uint32_t(std::ceil((first+boundary*field-.001)*Rate));
            // Erase the first broad pulse or split it with a short high glitch.
            // Either makes the next broad pulse appear to start the field.
            const uint32_t offset=notch ? 120 : 0, width=notch ? 10 : 273;
            std::fill_n(samples.begin()+start+offset,width,uint8_t(-10));
            TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
            TEST_ASSERT_TRUE(cvbs::valid());
            TEST_ASSERT_EQUAL(0,cvbs::signalInfo().rasterLines);
            TEST_ASSERT_TRUE(cvbs::signalInfo().measured);
            for(unsigned y : {10u,70u,130u}) {
                const auto *row=&image[y*cvbs::Width];
                TEST_ASSERT_TRUE(row[40]+30 < row[120]);
                TEST_ASSERT_TRUE(row[120]+30 < row[220]);
            }
            // With clean sync again, the exact timing family returns immediately.
            samples=capture(.001,Count,standard);
            TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
            TEST_ASSERT_EQUAL(standard.lines,cvbs::signalInfo().rasterLines);
        }
    }
}
void test_unknown_parity_and_reset() {
    // Starts among pre-equalising pulses: full field boundary, no preceding H.
    const auto samples=capture(19.90e-3);
    TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
    TEST_ASSERT_EQUAL(625,cvbs::signalInfo().rasterLines);
    TEST_ASSERT_EQUAL(0,cvbs::signalInfo().field);
    cvbs::reset();
    TEST_ASSERT_FALSE(cvbs::signalInfo().measured);
    TEST_ASSERT_EQUAL(0,cvbs::signalInfo().rasterLines);
}
void test_interlace_requires_distinct_records_and_expires() {
    for (auto standard : {Pal,Ntsc}) {
        cvbs::reset();
        const auto clean=capture(.001,Count,standard);
        // Even if every displayed picture starts on the same field, the two
        // consecutive boundaries inside each record prove opposite phases.
        for(unsigned seq=1;seq<=3;++seq) {
            for(unsigned repeat=0;repeat<4;++repeat) {
                TEST_ASSERT_TRUE(cvbs::decode(view(clean,true,Rate,seq),image.data(),image.size()));
                TEST_ASSERT_EQUAL(seq==3,cvbs::signalInfo().interlaced);
            }
        }
        // A cut in the pre-equalising interval leaves the first phase unknown.
        const double field=standard.line*standard.lines/2;
        const double first=standard.lines==625 ? 0 : 3*standard.line;
        const auto partial=capture(first+field-standard.line,Count,standard);
        for(unsigned seq=4;seq<=11;++seq) {
            TEST_ASSERT_TRUE(cvbs::decode(view(partial,true,Rate,seq),image.data(),image.size()));
            TEST_ASSERT_EQUAL(0,cvbs::signalInfo().field);
            TEST_ASSERT_EQUAL(seq<11,cvbs::signalInfo().interlaced);
        }
        for(unsigned seq=12;seq<=14;++seq)
            TEST_ASSERT_TRUE(cvbs::decode(view(clean,true,Rate,seq),image.data(),image.size()));
        TEST_ASSERT_TRUE(cvbs::signalInfo().interlaced);
        const auto blank=std::vector<uint16_t>(Count,0);
        TEST_ASSERT_FALSE(cvbs::decode(view(blank,true,Rate,15),image.data(),image.size()));
        TEST_ASSERT_FALSE(cvbs::signalInfo().interlaced);
        TEST_ASSERT_TRUE(cvbs::decode(view(clean,true,Rate,16),image.data(),image.size()));
        TEST_ASSERT_FALSE(cvbs::signalInfo().interlaced);
    }
}
void test_interlace_resets_on_timing_and_view_change() {
    unsigned seq=1;
    for (auto standard : {Pal,Ntsc,Pal}) {
        const auto samples=capture(.001,Count,standard);
        for(unsigned n=0;n<3;++n) {
            TEST_ASSERT_TRUE(cvbs::decode(view(samples,true,Rate,seq++),image.data(),image.size()));
            TEST_ASSERT_EQUAL(n==2,cvbs::signalInfo().interlaced);
        }
    }
    cvbs::reset();
    TEST_ASSERT_FALSE(cvbs::signalInfo().interlaced);
    const auto samples=capture(.001);
    TEST_ASSERT_TRUE(cvbs::decode(view(samples,true,Rate,seq),image.data(),image.size()));
    TEST_ASSERT_FALSE(cvbs::signalInfo().interlaced);
}
void test_clock_variation_missing_pulse_and_short_record() {
    for(double scale : {.99,1.01}) {
        cvbs::reset();
        const Standard standard{Pal.line*scale,625};
        const auto samples=capture(.025,Count,standard,Rate,true);
        TEST_ASSERT_TRUE(cvbs::decode(view(samples),image.data(),image.size()));
        TEST_ASSERT_EQUAL(625,cvbs::signalInfo().rasterLines);
        TEST_ASSERT_EQUAL(1,cvbs::signalInfo().field);
    }
    // Enough for most of a field but not two complete boundaries after a cut.
    const auto shortField=capture(.00008,210000);
    TEST_ASSERT_FALSE(cvbs::decode(view(shortField),image.data(),image.size()));
    TEST_ASSERT_FALSE(cvbs::signalInfo().measured);
}
// Independent scalar PAL encoder: RGB primaries, continuous carrier, alternating
// V and swinging burst. It operates on the existing video-trigger pulse fixture.
std::vector<uint16_t> colourCapture(bool alternate=true,uint32_t rate=12500000,double start=.025) {
    constexpr double tau=6.283185307179586;
    auto data=capture(start,std::min<uint32_t>(520192,uint32_t(rate*.04161536)),Pal,rate);
    unsigned row=0;
    for(unsigned i=1;i+uint32_t(rate*64e-6)<data.size();++i) {
        if(int8_t(data[i])!=-60 || int8_t(data[i-1])==-60)continue;
        unsigned end=i;while(end<data.size() && int8_t(data[end])==-60)++end;
        if(end-i<rate*3.5e-6 || end-i>rate*6.5e-6)continue;
        const double sign=alternate && (++row&1) ? -1 : 1;
        for(unsigned j=unsigned(rate*5.2e-6);j<unsigned(rate*62.8e-6);++j) {
            double t=double(j)/rate,angle=tau*4432700.0*(i+j)/rate+.37;
            double code=-10;
            if(t>=5.6e-6 && t<8e-6) code+=10*(-std::cos(angle)+sign*std::sin(angle));
            if(t>=12e-6 && t<62e-6) {
                unsigned bar=unsigned((t-12e-6)/ (50e-6/3));
                double r=bar==0 ? .6:0,g=bar==1 ? .6:0,b=bar==2 ? .6:0;
                double y=.299*r+.587*g+.114*b,u=.493*(b-y),v=.877*(r-y);
                code+=(50*7.0/3)*(y+u*std::cos(angle)+sign*v*std::sin(angle));
            }
            data[i+j]=uint8_t(int8_t(std::clamp(int(std::lround(code)),-128,127)));
        }
        i=end;
    }
    return data;
}
void test_colour_kernels_and_toggle_fallback() {
    const auto data=colourCapture();auto frame=view(data,true,12500000);
    std::vector<uint16_t> output(cvbs::Width*cvbs::Height);
    for(auto mode:{cvbs::ColourMode::High,cvbs::ColourMode::Fast}) {
        cvbs::colourMode(mode);cvbs::reset();
        TEST_ASSERT_TRUE(cvbs::decode(frame,reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
        TEST_ASSERT_TRUE(cvbs::colourActive());
        for(unsigned bar=0;bar<3;++bar) {
            unsigned pixel=output[70*cvbs::Width+42+bar*85];
            int rgb[]={int(pixel>>11)*255/31,int((pixel>>5)&63)*255/63,int(pixel&31)*255/31};
            TEST_ASSERT_INT_WITHIN(18,153,rgb[bar]);
            TEST_ASSERT_LESS_THAN(20,rgb[(bar+1)%3]);TEST_ASSERT_LESS_THAN(20,rgb[(bar+2)%3]);
        }

    }
    for(const auto &mono:{capture(.025,520192,Pal,12500000),colourCapture(false)}) {
        cvbs::reset();TEST_ASSERT_TRUE(cvbs::decode(view(mono,true,12500000),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
        TEST_ASSERT_FALSE(cvbs::colourActive());
    }
    // Output too small for RGB must remain safe and usable as mono.
    TEST_ASSERT_TRUE(cvbs::decode(frame,image.data(),image.size()));TEST_ASSERT_FALSE(cvbs::colourActive());
    cvbs::colourMode(cvbs::ColourMode::Off);
    TEST_ASSERT_FALSE(cvbs::valid());
    TEST_ASSERT_TRUE(cvbs::decode(frame,image.data(),image.size()));TEST_ASSERT_FALSE(cvbs::colourActive());
}
void test_colour_rates_and_borrowed_scratch() {
    scope::SpectrumStorage scratch{};
    std::vector<uint16_t> output(cvbs::Width*cvbs::Height);
    for(uint32_t rate:{12000000u,12500000u,20000000u,25000000u,12500000u}) {
        const auto data=colourCapture(true,rate,.0398);auto frame=view(data,true,rate);
        for(auto mode:{cvbs::ColourMode::High,cvbs::ColourMode::Fast}) {
            // Simulate FFT/Eye occupying the unions before returning to CVBS.
            for(auto &v:scratch.real)v=123.5f;
            for(auto &v:scratch.imaginary)v=-23.5f;
            new (&scratch.videoLine) scope::VideoLineScratch;
            new (&scratch.videoMix) scope::VideoMixScratch;
            cvbs::colourMode(mode);cvbs::reset();
            char context[64];std::snprintf(context,sizeof context,"colour rate %u mode %u",rate,unsigned(mode));
            TEST_ASSERT_TRUE_MESSAGE(cvbs::decode(frame,reinterpret_cast<uint8_t*>(output.data()),output.size()*2,&scratch.videoLine,&scratch.videoMix),context);
            TEST_ASSERT_TRUE_MESSAGE(cvbs::colourActive(),context);
            for(unsigned bar=0;bar<3;++bar) {
                unsigned pixel=output[70*cvbs::Width+42+bar*85];
                int rgb[]={int(pixel>>11)*255/31,int((pixel>>5)&63)*255/63,int(pixel&31)*255/31};
                TEST_ASSERT_INT_WITHIN(30,153,rgb[bar]);
                TEST_ASSERT_LESS_THAN(35,rgb[(bar+1)%3]);TEST_ASSERT_LESS_THAN(35,rgb[(bar+2)%3]);
            }
        }
    }
    const auto tooShort=colourCapture(true,30000000,.0398);
    cvbs::reset();TEST_ASSERT_FALSE(cvbs::decode(view(tooShort,true,30000000),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
    cvbs::colourMode(cvbs::ColourMode::Off);
}
// Independent NTSC-M encoder, using the ITU-R BT.470 I/Q axes (33 degrees),
// not the decoder's U/V matrix. 7.5-IRE setup, continuous 3.579545-MHz carrier,
// fixed negative-U burst and 525/59.94 sync. The same generator also produces
// deliberate wrong-carrier, PAL-like swinging-burst and weak-burst fixtures.
std::vector<uint16_t> ntscCapture(uint32_t rate=12500000,double start=.025,
                                double frequency=3579545.454545,double amplitude=25,
                                bool swing=false,double setup=.075) {
    constexpr double tau=6.283185307179586;
    auto data=capture(start,std::min<uint32_t>(520192,uint32_t(std::lround(rate*.04161536))) & ~3u,Ntsc,rate);
    unsigned row=0;
    for(unsigned i=1;i+uint32_t(rate*Ntsc.line)<data.size();++i) {
        if(int8_t(data[i])!=-60 || int8_t(data[i-1])==-60)continue;
        unsigned end=i;while(end<data.size() && int8_t(data[end])==-60)++end;
        if(end-i<rate*3.5e-6 || end-i>rate*6.5e-6)continue;
        ++row;
        for(unsigned j=unsigned(rate*5.2e-6);j<unsigned(rate*62.1e-6);++j) {
            const double t=double(j)/rate,angle=tau*frequency*(start+double(i+j)/rate)+.73;
            double code=-10;
            if(t>=5.3e-6 && t<7.9e-6)
                code-=amplitude*std::cos(angle+(swing ? (row&1 ? 1 : -1)*tau/8 : 0));
            if(t>=9.2e-6 && t<62e-6) {
                // Black, red, green, blue, white: include black/white references
                // to catch setup and gain errors, not only hue/polarity errors.
                const unsigned bar=t<12e-6 ? 0 : std::min(4u,unsigned((t-12e-6)/(50e-6/5)));
                const double r=(bar==1 || bar==4) ? .6 : 0;
                const double g=(bar==2 || bar==4) ? .6 : 0;
                const double b=(bar==3 || bar==4) ? .6 : 0;
                const double y=.299*r+.587*g+.114*b;
                const double inPhase=.596*r-.274*g-.322*b;
                const double quadrature=.211*r-.523*g+.312*b;
                const double iqAngle=angle+123*tau/360;
                code+=125*(setup+(1-setup)*(y+inPhase*std::cos(iqAngle)+quadrature*std::sin(iqAngle)));
            }
            data[i+j]=uint8_t(int8_t(std::clamp(int(std::lround(code)),-128,127)));
        }
        i=end;
    }
    return data;
}
void ntscBars(const std::vector<uint16_t> &output,int tolerance=25) {
    for(unsigned bar=0;bar<5;++bar) {
        unsigned pixel=output[70*cvbs::Width+25+bar*51];
        int rgb[]={int(pixel>>11)*255/31,int((pixel>>5)&63)*255/63,int(pixel&31)*255/31};
        for(unsigned channel=0;channel<3;++channel)
            TEST_ASSERT_INT_WITHIN(tolerance,(bar==channel+1 || bar==4) ? 153 : 0,rgb[channel]);
    }
}
void test_ntsc_colour_and_identification_without_rendering() {
    std::vector<uint16_t> output(cvbs::Width*cvbs::Height);
    for(uint32_t rate:{12000000u,12500000u,20000000u,25000000u}) {
        // At the higher rates start immediately before V sync so two complete
        // vertical groups fit the hardware's 520192-sample record.
        const auto data=ntscCapture(rate,rate>=20000000 ? .0166 : .025);
        for(auto mode:{cvbs::ColourMode::Off,cvbs::ColourMode::High,cvbs::ColourMode::Fast}) {
            cvbs::colourMode(mode);cvbs::reset();
            TEST_ASSERT_TRUE(cvbs::decode(view(data,true,rate),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
            TEST_ASSERT_TRUE(cvbs::signalInfo().system==ColourSystem::Ntsc);
            TEST_ASSERT_EQUAL(525,cvbs::signalInfo().rasterLines);
            TEST_ASSERT_UINT32_WITHIN(3,59940,cvbs::signalInfo().fieldMilliHz);
            TEST_ASSERT_EQUAL(mode!=cvbs::ColourMode::Off,cvbs::colourActive());
            if(cvbs::colourActive())ntscBars(output);
        }
    }
}
void test_colour_identity_changes_and_rejects_unsupported_bursts() {
    std::vector<uint16_t> output(cvbs::Width*cvbs::Height);
    for(auto mode:{cvbs::ColourMode::Off,cvbs::ColourMode::High,cvbs::ColourMode::Fast}) {
        cvbs::colourMode(mode);
        // No reset between sources: do not keep an old standard on a mono,
        // unsupported or unplugged input, including when colour is Off.
        for(unsigned kind:{0u,1u,2u,3u,4u,5u,6u,1u,0u}) {
            auto data=kind==0 ? colourCapture() : kind==1 ? ntscCapture() :
                      kind==2 ? ntscCapture(12500000,.025,4433618.75) :
                      kind==3 ? ntscCapture(12500000,.025,3579545.45,25,true) :
                      kind==4 ? ntscCapture(12500000,.025,3579545.45,1) :
                      kind==5 ? capture(.025,520192,Ntsc,12500000) : colourCapture(false);
            TEST_ASSERT_TRUE(cvbs::decode(view(data,true,12500000),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
            const auto expected=kind==0 ? ColourSystem::Pal : kind==1 ? ColourSystem::Ntsc : ColourSystem::Unknown;
            TEST_ASSERT_TRUE(cvbs::signalInfo().system==expected);
            TEST_ASSERT_EQUAL(mode!=cvbs::ColourMode::Off && kind<2,cvbs::colourActive());
        }
        std::vector<uint16_t> blank(520192,0);
        TEST_ASSERT_FALSE(cvbs::decode(view(blank,true,12500000),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
        TEST_ASSERT_TRUE(cvbs::signalInfo().system==ColourSystem::Unknown);
    }
}
void test_ntsc_frequency_offset_wrap_and_short_output() {
    std::vector<uint16_t> output(cvbs::Width*cvbs::Height);
    for(double offset:{-1000.0,900.0}) {
        const auto data=ntscCapture(12500000,.025,3579545.454545+offset);
        cvbs::colourMode(cvbs::ColourMode::Fast);cvbs::reset();
        TEST_ASSERT_TRUE(cvbs::decode(view(data,true,12500000),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
        TEST_ASSERT_TRUE(cvbs::colourActive());ntscBars(output);
        const auto expected=output;
        const uint32_t count=data.size(),origin=12344;
        std::vector<uint16_t> lanes[4];for(auto &lane:lanes)lane.resize(count/4);
        for(uint32_t i=0;i<count;++i) { const uint32_t at=(origin+i)%count;lanes[at&3][at>>2]=data[i]; }
        FrameMetadata m;m.samples=m.ring=count;m.origin=origin;m.layout=Layout::FourBanks;
        m.samplesPerSecond={12500000,1};m.channels[1].enabled=false;
        const uint16_t *banks[4]{lanes[0].data(),lanes[1].data(),lanes[2].data(),lanes[3].data()};
        cvbs::reset();
        TEST_ASSERT_TRUE(cvbs::decode(FrameView(m,banks,count/4),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
        TEST_ASSERT_EQUAL_UINT16_ARRAY(expected.data(),output.data(),output.size());
        TEST_ASSERT_TRUE(cvbs::decode(view(data,true,12500000),image.data(),image.size()));
        TEST_ASSERT_FALSE(cvbs::colourActive());
        TEST_ASSERT_TRUE(cvbs::signalInfo().system==ColourSystem::Ntsc);
    }
}
void test_single_burst_impulse_keeps_usable_colour() {
    std::vector<uint16_t> output(cvbs::Width*cvbs::Height);
    struct Case { bool ntsc; unsigned after; int impulse; };
    // Bursts in the initial identification set, spread carrier probes and
    // displayed rows. One 80-ns positive impulse must not veto a whole field
    // when the recovered carrier phase is still usable. These fell back to
    // mono with the original NTSC per-burst purity check.
    for(const auto test:{Case{false,207500,30},Case{false,235000,50},
                         Case{true,122000,125},Case{true,125000,50},
                         Case{true,128000,70},Case{true,200000,70}}) {
        auto data=test.ntsc ? ntscCapture() : colourCapture();
        unsigned at=test.after;
        for(;at+800<data.size();++at) {
            if(int8_t(data[at])!=-60 || int8_t(data[at-1])==-60)continue;
            unsigned end=at;while(end<data.size() && int8_t(data[end])==-60)++end;
            if(end-at>43 && end-at<82)break; // Normal 4.7-us H sync at 12.5 MSa/s.
        }
        TEST_ASSERT_LESS_THAN(data.size(),at+800);
        data[at+82]=uint8_t(int8_t(test.impulse)); // 6.56 us after H sync.
        for(auto mode:{cvbs::ColourMode::Off,cvbs::ColourMode::High,cvbs::ColourMode::Fast}) {
            cvbs::colourMode(mode);cvbs::reset();
            TEST_ASSERT_TRUE(cvbs::decode(view(data,true,12500000),reinterpret_cast<uint8_t*>(output.data()),output.size()*2));
            TEST_ASSERT_TRUE(cvbs::signalInfo().system==(test.ntsc ? ColourSystem::Ntsc : ColourSystem::Pal));
            TEST_ASSERT_EQUAL(mode!=cvbs::ColourMode::Off,cvbs::colourActive());
            if(test.ntsc && cvbs::colourActive())ntscBars(output);
        }
    }
}
int main(int,char **) {
    UNITY_BEGIN();
    RUN_TEST(test_pal_picture_and_measured_rates);
    RUN_TEST(test_loss_and_recovery);
    RUN_TEST(test_input_guards);
    RUN_TEST(test_capture_phase_and_banked_wrap);
    RUN_TEST(test_both_standards_partial_sync_parity_and_rates);
    RUN_TEST(test_525_picture_and_live_standard_change);
    RUN_TEST(test_nonstandard_timing_is_not_identified);
    RUN_TEST(test_damaged_vertical_boundary_keeps_usable_picture);
    RUN_TEST(test_unknown_parity_and_reset);
    RUN_TEST(test_interlace_requires_distinct_records_and_expires);
    RUN_TEST(test_interlace_resets_on_timing_and_view_change);
    RUN_TEST(test_clock_variation_missing_pulse_and_short_record);
    RUN_TEST(test_colour_kernels_and_toggle_fallback);
    RUN_TEST(test_colour_rates_and_borrowed_scratch);
    RUN_TEST(test_ntsc_colour_and_identification_without_rendering);
    RUN_TEST(test_colour_identity_changes_and_rejects_unsupported_bursts);
    RUN_TEST(test_ntsc_frequency_offset_wrap_and_short_output);
    RUN_TEST(test_single_burst_impulse_keeps_usable_colour);
    return UNITY_END();
}
