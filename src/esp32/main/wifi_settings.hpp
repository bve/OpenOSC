#pragma once
#include "esp_wifi.h"
#include "soc/soc_caps.h"
#include "openosc/companion/wifi_band.hpp"
#include "openosc/companion/wifi_power.hpp"
#include "network_identity.hpp"
#include <cstring>

namespace openosc::companion {
inline constexpr char WifiPowerKey[] = "wifi_power";
inline constexpr char WifiBandKey[] = "wifi_band";
inline constexpr char StationChannelKey[] = "sta_chan";
// 5 GHz is a stored band, not a property of the chip name. Chips without it stay on 2.4 GHz.
inline bool wifiSupports5GHz() {
#if SOC_WIFI_SUPPORT_5G
    return true;
#else
    return false;
#endif
}
inline uint8_t savedWifiBand(nvs_handle_t nvs) {
    uint8_t band = uint8_t(DefaultWifiBand);
    if (!nvs || nvs_get_u8(nvs, WifiBandKey, &band) != ESP_OK || !wifiBandValid(band)) band = uint8_t(DefaultWifiBand);
    if (wifiBandIs5GHz(band) && !wifiSupports5GHz()) band = uint8_t(DefaultWifiBand);
    return band;
}
// Channel 1 on 2.4 GHz, channel 36 on 5 GHz. The access point uses this. Station mode does not.
inline uint8_t accessPointChannel(uint8_t band) { return wifiBandIs5GHz(band) ? 36 : 1; }
// After esp_wifi_start(). A dual-band module keeps both bands so station scans, roaming and
// band steering can use either. Chips without 5 GHz are left as the driver started them.
inline esp_err_t enableDualBand() {
#if SOC_WIFI_SUPPORT_5G
    return esp_wifi_set_band_mode(WIFI_BAND_MODE_AUTO);
#else
    return ESP_OK;
#endif
}
inline WifiBand bandOf(const wifi_ap_record_t &ap) {
    return ap.primary > 14 ? WifiBand::GHz5 : WifiBand::GHz24;
}
inline uint8_t bandBit(const wifi_ap_record_t &ap) {
    return bandOf(ap) == WifiBand::GHz5 ? WifiBand5Bit : WifiBand24Bit;
}
inline uint8_t wifiGeneration(const wifi_ap_record_t &ap) {
    if (ap.phy_11ax) return WifiGeneration6;
    if (ap.phy_11ac) return WifiGeneration5;
    if (ap.phy_11n) return WifiGeneration4;
    return 0;
}
inline WifiSecurity wifiSecurity(wifi_auth_mode_t mode) {
    switch (mode) {
    case WIFI_AUTH_OPEN: return WifiSecurity::Open;
    case WIFI_AUTH_WEP: return WifiSecurity::Wep;
    case WIFI_AUTH_WPA_PSK: return WifiSecurity::Wpa;
    case WIFI_AUTH_WPA2_PSK: return WifiSecurity::Wpa2;
    case WIFI_AUTH_WPA_WPA2_PSK: return WifiSecurity::WpaWpa2;
    case WIFI_AUTH_WPA2_ENTERPRISE: return WifiSecurity::Wpa2Enterprise;
    case WIFI_AUTH_WPA3_PSK: return WifiSecurity::Wpa3;
    case WIFI_AUTH_WPA2_WPA3_PSK: return WifiSecurity::Wpa2Wpa3;
    case WIFI_AUTH_WAPI_PSK: return WifiSecurity::Wapi;
    case WIFI_AUTH_OWE: return WifiSecurity::Owe;
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENT_192: return WifiSecurity::Wpa3Enterprise;
    default: return mode == WIFI_AUTH_OPEN ? WifiSecurity::Open : WifiSecurity::Other;
    }
}
inline uint8_t savedWifiPower(nvs_handle_t nvs) {
    uint8_t power;
    return nvs && nvs_get_u8(nvs, WifiPowerKey, &power) == ESP_OK && wifiPowerValid(power) ? power : DefaultWifiPower;
}

inline void accessPointSettings(wifi_config_t &wifi, const char *name, const char *password, uint8_t band) {
    const auto length = std::strlen(name);
    std::memcpy(wifi.ap.ssid, name, length);
    std::memcpy(wifi.ap.password, password, std::strlen(password));
    wifi.ap.ssid_len = length;
    wifi.ap.channel = accessPointChannel(band);
    wifi.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wifi.ap.max_connection = 3;
}

// `channel` 0 leaves the choice to the scan. A chosen single-band network passes its channel so
// the first look starts there; roaming can still move (BTM clears a fixed channel).
inline void stationSettings(wifi_config_t &wifi, const char *ssid, const char *password, uint8_t channel = 0) {
    std::memcpy(wifi.sta.ssid, ssid, std::strlen(ssid));
    std::memcpy(wifi.sta.password, password, std::strlen(password));
    wifi.sta.channel = channel;
    wifi.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wifi.sta.bssid_set = false;
    wifi.sta.channel = 0;
    wifi.sta.threshold.authmode = *password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wifi.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
#if SOC_WIFI_SUPPORT_5G
    wifi.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wifi.sta.threshold.rssi_5g_adjustment = 10;
    wifi.sta.rm_enabled = 1;
    wifi.sta.btm_enabled = 1;
    wifi.sta.mbo_enabled = 1;
    wifi.sta.ft_enabled = 1;
#endif
}
}
