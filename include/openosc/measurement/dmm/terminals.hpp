#pragma once
#include "openosc/i18n/text.hpp"
#include "openosc/measurement/dmm/function.hpp"

namespace openosc::dmm {
class Terminals {
public:
    static const char *forFunction(Function function) {
        if (function==Function::CurrentDc || function==Function::CurrentAc) return "COM+10A";
        if (function==Function::MilliampsDc || function==Function::MilliampsAc || function==Function::CurrentLoop) return "COM+mA";
        if (function==Function::Resistance) return i18n::tr(TextId::FunctionResistance);
        if (function==Function::Continuity) return i18n::tr(TextId::FunctionContinuity);
        if (function==Function::Diode) return i18n::tr(TextId::FunctionDiode);
        if (function==Function::Capacitance) return i18n::tr(TextId::FunctionCapacitance);
        if (function==Function::Temperature) return i18n::tr(TextId::Temperature);
        return function<Function::Unknown ? "COM+V" : "";
    }
};
} // namespace openosc::dmm
