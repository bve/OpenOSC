#include "http_origin.hpp"
#include <cstdio>
#include <cstring>

namespace openosc::companion {
bool httpSameOrigin(httpd_req_t *req) {
    // Every browser POST must prove it originated on this HTTP origin.
    char origin[80], host[70], expected[80];
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof origin) != ESP_OK ||
        httpd_req_get_hdr_value_str(req, "Host", host, sizeof host) != ESP_OK || !*host) return false;
    const int size = std::snprintf(expected, sizeof expected, "http://%s", host);
    return size >= 0 && size < int(sizeof expected) && !std::strcmp(origin, expected);
}
}
