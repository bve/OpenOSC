#pragma once
#include "esp_http_client.h"
#include "openosc/companion/module_update.hpp"
#include <cstddef>
#include <cstdint>

namespace openosc::companion::online {
inline constexpr unsigned UrlBytes = module_update::LinkBytes + 1;
using Channel = module_update::Channel;

// The links the online update loads: the release or dev file of the instrument's model and this module's
// chip, or links of the user's own (as Tasmota's OTA URL). Kept in NVS.
struct Links {
    Channel channel = Channel::Release;
    char firmware[UrlBytes]{}, module[UrlBytes]{};
};
Links load();
Channel channel(); // load().channel alone.
bool save(const Links &links);
// The links in use: the user's for Custom, else the preset for the model (0 while the instrument has not
// said: no preset). False when there is none.
bool firmwareUrl(const Links &links, uint16_t model, char (&url)[UrlBytes]);
bool moduleUrl(const Links &links, uint16_t model, char (&url)[UrlBytes]);

// One HTTPS file read in order; redirects are followed. last limits the bytes asked for (a Range request).
class HttpFile {
public:
    HttpFile() = default;
    HttpFile(const HttpFile &) = delete;
    ~HttpFile();
    // anyLength: also a reply without a length (chunked, as GitHub's API sends); size() is 0 then.
    bool open(const char *url, uint32_t last = 0, bool anyLength = false);
    uint32_t size() const { return size_; }
    bool read(void *out, size_t bytes);
    int readSome(char *out, size_t bytes); // What has come, up to bytes; 0 at the end, below 0 on an error.
private:
    esp_http_client_handle_t client_ = nullptr;
    uint32_t size_ = 0;
};
}
