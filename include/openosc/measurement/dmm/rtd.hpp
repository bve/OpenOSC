#pragma once
#include <cmath>
#include <cstdint>

namespace openosc::dmm {
// The probe the DMM's temperature reading comes from (GitHub #641): a thermocouple on mV DC, or a
// two-wire platinum RTD on resistance. Appended only: the index is what settings.json keeps.
enum class TemperatureSensor : uint8_t { Thermocouple, Pt100, Pt200, Pt500, Pt1000, Pt2000, Count };

// Platinum RTD of IEC 60751 (alpha 0.00385): the Callendar-Van Dusen equation over its whole range,
// -200..850 degC.
class Rtd {
public:
    static constexpr double A = 3.9083e-3, B = -5.775e-7, C = -4.183e-12;
    static constexpr double Minimum = -200, Maximum = 850;

    static constexpr bool rtd(TemperatureSensor sensor) {
        return sensor > TemperatureSensor::Thermocouple && sensor < TemperatureSensor::Count;
    }
    // R0, the resistance at 0 degC; 0 for a thermocouple or an unknown sensor.
    static constexpr unsigned nominalOhms(TemperatureSensor sensor) {
        constexpr unsigned ohms[] = {0, 100, 200, 500, 1000, 2000};
        static_assert(sizeof ohms / sizeof *ohms == unsigned(TemperatureSensor::Count), "an R0 per sensor");
        return sensor < TemperatureSensor::Count ? ohms[unsigned(sensor)] : 0;
    }
    // "Pt100".."Pt2000": the menu, SCPI, settings.json (lower case) and the session file use it; "" otherwise.
    static const char *name(TemperatureSensor sensor) {
        constexpr const char *names[] = {"", "Pt100", "Pt200", "Pt500", "Pt1000", "Pt2000"};
        static_assert(sizeof names / sizeof *names == unsigned(TemperatureSensor::Count), "a name per sensor");
        return sensor < TemperatureSensor::Count ? names[unsigned(sensor)] : "";
    }
    // Resistance of a sensor with R0 `nominalOhms` at `celsius`.
    static double resistance(double celsius, double nominalOhms) {
        const double t = celsius;
        double ratio = 1 + A * t + B * t * t;
        if (t < 0) ratio += C * (t - 100) * t * t * t;
        return nominalOhms * ratio;
    }
    // Temperature of a sensor with R0 `nominalOhms` reading `ohms`. False outside -200..850 degC
    // (an open or shorted probe, or another sensor) and for a reading that is not finite.
    static bool convert(double ohms, double nominalOhms, double &celsius) {
        if (!std::isfinite(ohms) || !(nominalOhms > 0)) return false;
        if (ohms < resistance(Minimum, nominalOhms) || ohms > resistance(Maximum, nominalOhms)) return false;
        const double ratio = ohms / nominalOhms;
        if (ratio >= 1) { // At or above 0 degC C is 0: the quadratic's root.
            celsius = (-A + std::sqrt(A * A - 4 * B * (1 - ratio))) / (2 * B);
            return true;
        }
        // Below 0 degC the curve is a monotonic quartic: invert it as TypeK does, to well below 0.001 degC.
        double low = Minimum, high = 0;
        for (unsigned i = 0; i < 40; ++i) {
            const double mid = (low + high) / 2;
            if (resistance(mid, nominalOhms) < ohms) low = mid;
            else high = mid;
        }
        celsius = (low + high) / 2;
        return true;
    }
};
} // namespace openosc::dmm
