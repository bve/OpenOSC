#include "online.hpp"
#include "target.hpp"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "nvs.h"
#include <cstdio>
#include <cstring>

namespace openosc::companion::online {
namespace {
constexpr char Namespace[] = "update";

// The ZT703S and ZT706S release from bve/OpenOSC, the ZT-702S port from its own repository.
// shortcut: no dev builds for the ZT703S/ZT706S, until bve/OpenOSC publishes them under a fixed tag.
const char *repository(uint16_t model) {
    return model == 702 ? "bve/OpenOSC-ZT702S" : model == 703 || model == 706 ? "bve/OpenOSC" : nullptr;
}
const char *devTag(uint16_t model) { return model == 702 ? "dev-702s" : nullptr; }

// The newest release, pre-releases included: GitHub names only the latest by a fixed link (releases/latest).
// Its API lists the releases newest first; the first tag "v<digit>..." counts (not dev-702s). Kept a minute:
// one check asks for the device's and the module's file in turn.
bool newestTag(const char *repo, char (&tag)[48]) {
    static char cached[48];
    static int64_t cachedAt;
    if (*cached && esp_timer_get_time() - cachedAt < 60000000) { std::memcpy(tag, cached, sizeof tag); return true; }
    char url[96];
    std::snprintf(url, sizeof url, "https://api.github.com/repos/%s/releases?per_page=5", repo);
    HttpFile list;
    if (!list.open(url, 0, true)) return false;
    module_update::ReleaseTag found;
    char chunk[256];
    for (int got; (got = list.readSome(chunk, sizeof chunk)) > 0;)
        if (found.feed(chunk, size_t(got))) {
            std::snprintf(cached, sizeof cached, "%s", found.tag());
            std::memcpy(tag, cached, sizeof tag);
            cachedAt = esp_timer_get_time();
            return true;
        }
    return false;
}

bool preset(Channel channel, uint16_t model, const char *file, char (&url)[UrlBytes]) {
    const char *repo = repository(model);
    if (!repo || (channel == Channel::Dev && !devTag(model))) return false;
    char tag[48];
    if (channel == Channel::PreRelease && !newestTag(repo, tag)) return false;
    const int n = channel == Channel::Dev
        ? std::snprintf(url, sizeof url, "https://github.com/%s/releases/download/%s/%s", repo, devTag(model), file)
        : channel == Channel::PreRelease
        ? std::snprintf(url, sizeof url, "https://github.com/%s/releases/download/%s/%s", repo, tag, file)
        : std::snprintf(url, sizeof url, "https://github.com/%s/releases/latest/download/%s", repo, file);
    return n > 0 && unsigned(n) < sizeof url;
}

bool chosen(const Links &links, const char *own, uint16_t model, const char *file, char (&url)[UrlBytes]) {
    if (links.channel != Channel::Custom) return preset(links.channel, model, file, url);
    std::snprintf(url, sizeof url, "%s", own);
    return !std::strncmp(url, "https://", 8); // Not plain http: what the device installs must not be changed on the way.
}
}

Channel channel() {
    nvs_handle_t nvs;
    uint8_t channel = 0;
    if (nvs_open(Namespace, NVS_READONLY, &nvs) != ESP_OK) return Channel::Release;
    if (nvs_get_u8(nvs, "channel", &channel) != ESP_OK || channel >= module_update::ChannelCount) channel = 0;
    nvs_close(nvs);
    return Channel(channel);
}

Links load() {
    Links links;
    nvs_handle_t nvs;
    if (nvs_open(Namespace, NVS_READONLY, &nvs) != ESP_OK) return links;
    uint8_t channel = 0;
    if (nvs_get_u8(nvs, "channel", &channel) == ESP_OK && channel < module_update::ChannelCount) links.channel = Channel(channel);
    size_t size = sizeof links.firmware;
    if (nvs_get_str(nvs, "firmware", links.firmware, &size) != ESP_OK) *links.firmware = 0;
    size = sizeof links.module;
    if (nvs_get_str(nvs, "module", links.module, &size) != ESP_OK) *links.module = 0;
    nvs_close(nvs);
    return links;
}

bool save(const Links &links) {
    nvs_handle_t nvs;
    if (nvs_open(Namespace, NVS_READWRITE, &nvs) != ESP_OK) return false;
    const bool ok = nvs_set_u8(nvs, "channel", uint8_t(links.channel)) == ESP_OK &&
                    nvs_set_str(nvs, "firmware", links.firmware) == ESP_OK &&
                    nvs_set_str(nvs, "module", links.module) == ESP_OK && nvs_commit(nvs) == ESP_OK;
    nvs_close(nvs);
    return ok;
}

bool firmwareUrl(const Links &links, uint16_t model, char (&url)[UrlBytes]) {
    char file[32];
    if (model == 702) std::snprintf(file, sizeof file, "OpenOSC-ZT702S.ZTK");
    else std::snprintf(file, sizeof file, "OpenOSC-Firmware-ZT%uS.OSC", unsigned(model)); // scripts/build_firmware.py
    return chosen(links, links.firmware, model, file, url);
}

bool moduleUrl(const Links &links, uint16_t model, char (&url)[UrlBytes]) {
    return chosen(links, links.module, model, "OpenOSC-Wireless-" OPENOSC_COMPANION_CHIP ".OSM", url);
}

HttpFile::~HttpFile() {
    if (!client_) return;
    esp_http_client_close(client_);
    esp_http_client_cleanup(client_);
}

bool HttpFile::open(const char *url, uint32_t last, bool anyLength) {
    esp_http_client_config_t config{};
    config.url = url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = 15000;
    config.buffer_size = 2048;    // GitHub's redirect headers are long.
    config.buffer_size_tx = 1024; // So is the signed link they lead to.
    client_ = esp_http_client_init(&config);
    if (!client_) return false;
    char range[32];
    if (last) {
        std::snprintf(range, sizeof range, "bytes=0-%lu", static_cast<unsigned long>(last));
        esp_http_client_set_header(client_, "Range", range);
    }
    for (unsigned hops = 0; hops < 5; ++hops) {
        if (esp_http_client_open(client_, 0) != ESP_OK) return false;
        const int64_t length = esp_http_client_fetch_headers(client_);
        const int status = esp_http_client_get_status_code(client_);
        if (status == 200 || status == 206) {
            if (anyLength && (length <= 0 || esp_http_client_is_chunked_response(client_))) { size_ = 0; return true; }
            if (length <= 0 || length > INT32_MAX) return false;
            size_ = uint32_t(length);
            return true;
        }
        if (status < 300 || status > 308 || esp_http_client_set_redirection(client_) != ESP_OK) return false;
        esp_http_client_close(client_);
    }
    return false;
}

int HttpFile::readSome(char *out, size_t bytes) { return esp_http_client_read(client_, out, int(bytes)); }

bool HttpFile::read(void *out, size_t bytes) {
    auto *to = static_cast<char *>(out);
    while (bytes) {
        const int got = esp_http_client_read(client_, to, int(bytes));
        if (got <= 0) return false;
        to += got;
        bytes -= size_t(got);
    }
    return true;
}
}
