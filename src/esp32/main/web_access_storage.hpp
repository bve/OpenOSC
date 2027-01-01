#pragma once

#include "network_identity.hpp"

namespace openosc::companion {
inline constexpr char WebCredentialsKey[] = "web_credentials";

inline bool clearWebCredentials(nvs_handle_t nvs) {
    const auto result = nvs_erase_key(nvs, WebCredentialsKey);
    return (result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(nvs) == ESP_OK;
}
}
