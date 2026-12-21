// The eye diagram, gated out of the ZT703S firmware (env:firmware): its fold and drawing
// (eye.cpp, eye_drawing.cpp) do not fit the board's flash reservation alongside the rest of
// the merge. The interface stays so Mode::Eye, its controls and settings keep compiling;
// nothing is folded or drawn, so the view shows an empty eye. env:zt706s_firmware and the
// GD32H737 firmware envs build the real eye.cpp / eye_drawing.cpp instead.
#include "openosc/ui/scope/eye.hpp"
#include "openosc/ui/scope/painter.hpp"
#include <limits>

namespace openosc::plot {
EyeHistory::MaskShape EyeHistory::maskShape(EyeMask) { return {}; }
size_t EyeHistory::bytesFor(unsigned, unsigned) { return std::numeric_limits<size_t>::max(); }
bool EyeHistory::empty() const { return true; }
unsigned EyeHistory::width() const { return 0; }
unsigned EyeHistory::height() const { return 0; }
uint32_t EyeHistory::records() const { return 0; }
EyeStatus EyeHistory::add(const scope::FrameView &, const EyeOptions &, const Axis *, unsigned, unsigned, float *, uint32_t) {
    return EyeStatus::Waiting;
}
bool EyeHistory::age(uint32_t, uint8_t) { return false; }
void EyeHistory::clear() { if (bytes_ && size_) std::memset(bytes_, 0, size_); }
void EyeHistory::changeMask(EyeMask, const Axis &) {}
EyeResult EyeHistory::result() const { return {}; }
EyeHistory::Planes EyeHistory::planes() const { return {}; }
bool EyeHistory::hasClockTrace() const { return false; }
bool EyeHistory::maskSpan(unsigned, uint16_t &, uint16_t &) const { return false; }
bool EyeHistory::maskCorners(int16_t (&)[6], int16_t (&)[6]) const { return false; }
int EyeHistory::thresholdRow() const { return -1; }
int EyeHistory::edgeColumn() const { return -1; }
void Painter::eye() {}
} // namespace openosc::plot
