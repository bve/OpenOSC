#pragma once
#include "openosc/board/capabilities.hpp"
#include "openosc/board/generated/vc152s.hpp"
#include "openosc/board/gpio.hpp"

namespace openosc::board {
struct Vc152s : Vc152sIdentity {
    static constexpr ModuleProfile Module = ModuleProfile::Vc152s;
    static constexpr uint16_t ModuleMaxMillivolts = 3000;
    static constexpr uint32_t FrontendSettleMs = 150;
    static constexpr bool WirelessCompanion = false;
    static constexpr bool DualPulseCounters = false;
    static constexpr bool SeparateProbeOutput = true;
    static constexpr bool FmcDisplay = true;
    static constexpr unsigned KeyCount = 15;
    static constexpr InputPin PowerKey{{Port::A, 5}, Pull::None};
    static constexpr Pin ChargeStatus{Port::C, 6};
    static constexpr bool Pe10LowInGenerator = false;
    static constexpr Capabilities Features{GeneratorDriver::SerialModule, false, false, DmmCounts::Counts25000, false, false};
    static constexpr uint16_t BootPowerControlWord = 0x1901;
    static constexpr uint16_t GeneratorControlBits = 0;
};
} // namespace openosc::board
