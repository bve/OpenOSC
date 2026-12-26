#pragma once

#include "bridge.hpp"
#include "module_hostname.hpp"
#include "scpi_trusted_hosts.hpp"
#include "web_access.hpp"

namespace openosc::companion {
class ScpiWebSocket {
public:
    ScpiWebSocket(Bridge &bridge, const ScpiTrustedHosts &trustedHosts, const ModuleHostname &hostname, WebAccess &access)
        : bridge_(bridge), trustedHosts_(trustedHosts), hostname_(hostname), access_(access) {}
    void poll(uint32_t now, uint32_t ipv4);
    void stop();

private:
    bool start();
    bool authorized(int fd);
    static esp_err_t handshake(httpd_req_t *req);
    static esp_err_t receive(httpd_req_t *req);
    static void disconnect(httpd_handle_t server, int fd);
    static void drain(void *context);

    Bridge &bridge_;
    const ScpiTrustedHosts &trustedHosts_;
    const ModuleHostname &hostname_;
    WebAccess &access_;
    WebAccess::Token token_{};
    std::atomic<uint32_t> policy_{0}, signOut_{0};
    httpd_handle_t server_ = nullptr;
    std::atomic<int> client_{-1};
    std::atomic<bool> workQueued_{false};
    uint32_t ipv4_ = 0, retryAt_ = 0;
    bool fragmented_ = false;
    uint8_t input_[1024]{};
};
}
