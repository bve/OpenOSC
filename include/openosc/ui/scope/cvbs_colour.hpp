#pragma once
#include "openosc/acquisition/frame.hpp"
#include "openosc/acquisition/video_scratch.hpp"
namespace openosc::plot::cvbs_colour {
// Scratch is shared by successive lines; never owns or changes capture memory.
// PAL 625/50 and NTSC 525/59.94 at 12..30 MSa/s. Other encodings remain Unknown.
enum class System : uint8_t { Unknown, Pal, Ntsc };
void bind(scope::VideoLineScratch *,scope::VideoMixScratch *);
void invalidate();
// Burst identification also runs with rendering Off; that only reads short windows.
System prepare(const scope::FrameView &, const uint32_t *lines, unsigned count,
               uint16_t raster, bool render);
bool row(const scope::FrameView &, uint32_t start, uint16_t *dest, unsigned width, bool fast);
}
