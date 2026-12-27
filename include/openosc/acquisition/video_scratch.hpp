#pragma once
#include <cstdint>
namespace openosc::scope {
// CPU-only scratch overlaid on FFT's two transient 8-KiB buffers. Video and
// FFT/Eye are exclusive projections; neither capture nor DMA borrows this RAM.
struct VideoLineScratch {
    int16_t samples[2048], sine[1024];
    int16_t luma[25],chroma[25],fastLuma[25],fastChroma[25];
    uint16_t columns[256];
};
struct VideoMixScratch { int16_t u[2048],v[2048]; };
static_assert(sizeof(VideoLineScratch)<=8192 && sizeof(VideoMixScratch)==8192);
}
