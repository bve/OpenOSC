#pragma once
#include <cstdint>
#ifndef OPENOSC_CVBS_PROFILE
#define OPENOSC_CVBS_PROFILE 0
#endif
#if OPENOSC_CVBS_PROFILE
#ifdef __arm__
#include "stm32h7xx.h"
#else
#include <chrono>
#endif
#endif
namespace openosc::plot::cvbs_profile {
enum Stage { Threshold, Sync, Coefficients, Carrier, Levels, Read, Burst, Mix, FilterRgb, Mono, Draw, Count };
#if OPENOSC_CVBS_PROFILE
struct Counter { uint64_t ticks=0; uint32_t calls=0; };
extern Counter counters[Count];
inline uint32_t clock() {
#ifdef __arm__
    return DWT->CYCCNT;
#else
    return uint32_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
inline void clear() { for(auto &c:counters)c={}; }
inline double milliseconds(Stage s) {
#ifdef __arm__
    return double(counters[s].ticks)*1000/SystemCoreClock;
#else
    return double(counters[s].ticks)*1e-6;
#endif
}
struct Scope {
    Stage stage; uint32_t start;
    explicit Scope(Stage s):stage(s),start(clock()){}
    ~Scope(){counters[stage].ticks+=uint32_t(clock()-start);++counters[stage].calls;}
};
#else
inline void clear() {}
struct Scope { explicit Scope(Stage) {} };
#endif
}
