#include "local_name.hpp"
#include "network_identity.hpp"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include <cctype>
#include <cstdio>
#include <cstring>
#include <strings.h>

namespace openosc::companion {
bool LocalName::validHost(const char *name) {
    const size_t length = std::strlen(name);
    if (!length || length > HostBytes || name[0] == '-' || name[length - 1] == '-') return false;
    for (size_t i = 0; i < length; ++i)
        if (!std::isalnum(static_cast<unsigned char>(name[i])) && name[i] != '-') return false;
    return true;
}
void LocalName::setHost(const char *name) {
    std::snprintf(host_, sizeof host_, "%s", validHost(name) ? name : DefaultHost);
}
void LocalName::loadHost(nvs_handle_t nvs) {
    char name[HostBytes + 1]{};
    size_t size = sizeof name;
    if (nvs && nvs_get_str(nvs, HostNameKey, name, &size) == ESP_OK) setHost(name);
}
bool LocalName::matchesHttpOrigin(const char *origin, uint32_t ipv4) {
    char expected[sizeof "http://" + HostBytes + sizeof ".local"];
    std::snprintf(expected, sizeof expected, "http://%s.local", host_);
    if (!strcasecmp(origin, expected)) return true;
    if (!ipv4) return false;
    const in_addr ip{htonl(ipv4)};
    char address[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, &ip, address, sizeof address)) return false;
    std::snprintf(expected, sizeof expected, "http://%s", address);
    return !strcasecmp(origin, expected);
}

void LocalName::start() {
    if (running_) return;
    const auto result = mdns_init();
    if (result != ESP_OK) {
        ESP_LOGW("local_name", "mDNS startup failed: %s", esp_err_to_name(result));
        return;
    }
    running_ = true;
    const auto named = mdns_hostname_set(host_);
    if (named != ESP_OK) {
        ESP_LOGW("local_name", "Cannot advertise %s.local: %s", host_, esp_err_to_name(named));
        stop();
    }
}

void LocalName::stop() {
    if (!running_) return;
    mdns_free();
    running_ = false;
}
}
