#pragma once
#include "nvs.h"
#include <cstdint>

namespace openosc::companion {
class LocalName {
public:
    // The module's name on the network: what the router lists (DHCP) and <name>.local (mDNS). Settings > Wi-Fi.
    static constexpr char DefaultHost[] = "openosc";
    static constexpr unsigned HostBytes = 32;
    static const char *host() { return host_; }
    static bool validHost(const char *name); // 1-32 letters, digits and inner hyphens.
    static void setHost(const char *name);   // The default unless valid.
    static void loadHost(nvs_handle_t nvs);  // The saved one (network_identity.hpp HostNameKey), if any.
    static bool matchesHttpOrigin(const char *origin, uint32_t ipv4);
    void start();
    void stop();

private:
    static inline char host_[HostBytes + 1] = "openosc";
    bool running_ = false;
};
}
