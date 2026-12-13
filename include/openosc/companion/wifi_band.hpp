#pragma once
#include <cstdint>

namespace openosc::companion {
// The access point's band. Station mode does not lock the radio to one of these: a dual-band
// module uses both, and a saved network may name the channel it was chosen on. Not wifi_band_t.
enum class WifiBand : uint8_t { GHz24 = 0, GHz5 = 1 };
inline constexpr unsigned WifiBandCount = 2;
inline constexpr WifiBand DefaultWifiBand = WifiBand::GHz24;
// Bit 0 of a WifiBand reply's support byte: the module can use 5 GHz.
inline constexpr uint8_t WifiBand5GHz = 1;
// Bits of a scanned network. One name can be on one band or both.
inline constexpr uint8_t WifiBand24Bit = 1, WifiBand5Bit = 2;
inline constexpr bool wifiBandValid(uint8_t value) { return value < WifiBandCount; }
inline constexpr bool wifiBandIs5GHz(uint8_t value) { return value == uint8_t(WifiBand::GHz5); }
inline constexpr bool wifiNetworkBandsValid(uint8_t mask) {
    return mask != 0 && (mask & ~(WifiBand24Bit | WifiBand5Bit)) == 0;
}
// How the list names a network. Open is 0, so an older list can still read it as "secured or not".
enum class WifiSecurity : uint8_t {
    Open = 0, Wep, Wpa, Wpa2, WpaWpa2, Wpa2Enterprise, Wpa3, Wpa2Wpa3, Wapi, Owe, Wpa3Enterprise, Other
};
// 0: 802.11a/b/g only. 4, 5 and 6 are Wi-Fi 4, 5 and 6.
inline constexpr uint8_t WifiGeneration4 = 4, WifiGeneration5 = 5, WifiGeneration6 = 6;
}
