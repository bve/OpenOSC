#pragma once
#include <cstdint>

namespace openosc::companion {
inline constexpr int8_t SignalUnavailable = -128;

struct SignalLevels {
    int8_t wifi = SignalUnavailable;
    int8_t ble = SignalUnavailable;
    uint8_t apClients = 0;
};

enum class SignalQuality { Unavailable, Good, Fair, Weak };
constexpr bool signalValid(int dbm) { return dbm > SignalUnavailable && dbm <= 0; }
constexpr SignalQuality signalQuality(int dbm) {
    if (!signalValid(dbm)) return SignalQuality::Unavailable;
    if (dbm >= -60) return SignalQuality::Good;
    return dbm >= -75 ? SignalQuality::Fair : SignalQuality::Weak;
}
}
