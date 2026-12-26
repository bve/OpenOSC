#include "web_access.hpp"
#include "web_access_storage.hpp"
#include "http_fields.hpp"
#include "esp_random.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
extern "C" {
#include "mbedtls/constant_time.h"
}
#include "mbedtls/md.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/platform_util.h"
#include <cstdio>
#include <cstring>
#include <string_view>

namespace openosc::companion {
namespace {
constexpr char PrefixesKey[] = "scpi_prefixes";
constexpr char CookieName[] = "openosc_session=";
constexpr size_t PayloadSize = 34, MacSize = 32;

bool derive(const char *password, const uint8_t (&salt)[16], uint8_t (&out)[32]) {
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, reinterpret_cast<const uint8_t *>(password),
        std::strlen(password), salt, sizeof salt, 10000, sizeof out, out) == 0;
}

void encode(const uint8_t *bytes, size_t size, char *out) {
    constexpr char Digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        out[2 * i] = Digits[bytes[i] >> 4];
        out[2 * i + 1] = Digits[bytes[i] & 15];
    }
}

bool sign(const uint8_t *key, WebAccess::Token &token) {
    uint8_t mac[MacSize];
    if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32,
                       reinterpret_cast<const uint8_t *>(token.data()), PayloadSize, mac) != 0) return false;
    encode(mac, sizeof mac, token.data() + PayloadSize);
    return true;
}

bool ipv4Bytes(std::string_view address, uint8_t *out) {
    for (unsigned i = 0; i < 4; ++i) {
        const auto dot = address.find('.');
        const auto part = address.substr(0, dot);
        if (part.empty() || part.size() > 3 || (part.size() > 1 && part.front() == '0') ||
            (dot == std::string_view::npos) != (i == 3)) return false;
        char decimal[4]{};
        std::memcpy(decimal, part.data(), part.size());
        uint32_t value;
        if (!web::decimal(decimal, value, 255)) return false;
        out[i] = value;
        if (dot != std::string_view::npos) address.remove_prefix(dot + 1);
    }
    return true;
}

// Validate the complete numeric address before calling lwIP, whose parser also accepts
// abbreviated IPv4 addresses and trailing characters on IPv6 addresses.
bool ipv6Bytes(std::string_view address, uint8_t *out) {
    char host[INET6_ADDRSTRLEN]{};
    const auto tail = address.rfind(':') + 1;
    if (address.find('.') != std::string_view::npos) {
        uint8_t ipv4[4];
        if (!ipv4Bytes(address.substr(tail), ipv4)) return false;
        std::memcpy(host, address.data(), tail);
        const int size = std::snprintf(host + tail, sizeof host - tail, "%x:%x",
                                      (unsigned(ipv4[0]) << 8) | ipv4[1], (unsigned(ipv4[2]) << 8) | ipv4[3]);
        if (size < 0 || size_t(size) >= sizeof host - tail) return false;
        address = host;
    } else {
        std::memcpy(host, address.data(), address.size());
    }
    const auto compressed = address.find("::");
    if (compressed != std::string_view::npos && address.find("::", compressed + 1) != std::string_view::npos)
        return false;
    unsigned groups = 0;
    for (size_t i = 0; i < address.size();) {
        if (i == compressed) {
            i += 2;
            continue;
        }
        const auto begin = i;
        while (i < address.size() && web::hex(address[i]) >= 0) ++i;
        if (i == begin || i - begin > 4) return false;
        ++groups;
        if (i < address.size() && i != compressed) {
            if (address[i] != ':' || ++i == address.size()) return false;
        }
    }
    return (compressed == std::string_view::npos ? groups == 8 : groups < 8) &&
           inet_pton(AF_INET6, host, out) == 1;
}

struct Prefix {
    int family;
    uint32_t bits;
    uint8_t address[16]{};
};

bool parse(std::string_view line, Prefix &prefix) {
    const auto slash = line.find('/');
    auto address = line.substr(0, slash);
    const auto zone = address.find('%');
    if (zone != std::string_view::npos) {
        const auto suffix = address.substr(zone + 1);
        if (suffix.empty() || suffix.find_first_of("% \t\r") != std::string_view::npos) return false;
        address = address.substr(0, zone);
    }
    if (address.empty() || address.size() >= INET6_ADDRSTRLEN) return false;
    const bool ipv4 = address.find(':') == std::string_view::npos;
    prefix.family = ipv4 ? AF_INET : AF_INET6;
    const unsigned width = ipv4 ? 32 : 128;
    prefix.bits = width;
    if (!(ipv4 ? ipv4Bytes(address, prefix.address) : ipv6Bytes(address, prefix.address))) return false;
    // Link-local scope IDs are local to the client and are not part of the prefix.
    if (zone != std::string_view::npos &&
        (ipv4 || prefix.address[0] != 0xfe || (prefix.address[1] & 0xc0) != 0x80)) return false;
    if (slash != std::string_view::npos) {
        const auto length = line.substr(slash + 1);
        char digits[4]{};
        if (length.size() >= sizeof digits) return false;
        std::memcpy(digits, length.data(), length.size());
        if (!web::decimal(digits, prefix.bits, width)) return false;
    }
    constexpr uint8_t Mapped[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (!ipv4 && prefix.bits >= 96 && std::memcmp(prefix.address, Mapped, sizeof Mapped) == 0) {
        prefix.family = AF_INET;
        prefix.bits -= 96;
        std::memcpy(prefix.address, prefix.address + sizeof Mapped, 4);
    }
    for (unsigned i = 0; i < sizeof prefix.address; ++i) {
        if (i * 8 >= prefix.bits) prefix.address[i] = 0;
        else if ((i + 1) * 8 > prefix.bits) prefix.address[i] &= 0xff << ((i + 1) * 8 - prefix.bits);
    }
    return true;
}

std::string_view nextLine(std::string_view &text) {
    const auto end = text.find('\n');
    auto line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
}

bool matches(const Prefix &prefix, int family, const uint8_t *address) {
    if (prefix.family != family) return false;
    const unsigned bytes = prefix.bits / 8, last = prefix.bits % 8;
    return std::memcmp(prefix.address, address, bytes) == 0 &&
           (!last || (address[bytes] & (0xff << (8 - last))) == prefix.address[bytes]);
}

bool allowed(const char *prefixes, int socket) {
    sockaddr_storage peer{};
    socklen_t size = sizeof peer;
    if (getpeername(socket, reinterpret_cast<sockaddr *>(&peer), &size) != 0) return false;
    int family = peer.ss_family;
    const uint8_t *address;
    if (family == AF_INET) {
        address = reinterpret_cast<const uint8_t *>(&reinterpret_cast<const sockaddr_in &>(peer).sin_addr);
    } else if (family == AF_INET6) {
        const auto &ip = reinterpret_cast<const sockaddr_in6 &>(peer).sin6_addr;
        address = ip.s6_addr;
        if (IN6_IS_ADDR_V4MAPPED(&ip)) {
            family = AF_INET;
            address += 12;
        }
    } else return false;
    std::string_view text(prefixes);
    while (!text.empty()) {
        Prefix prefix{};
        if (parse(nextLine(text), prefix) && matches(prefix, family, address)) return true;
    }
    return false;
}
}

void WebAccess::load(nvs_handle_t nvs) {
    nvs_ = nvs;
    size_t size = sizeof credentials_;
    const auto result = nvs_get_blob(nvs, WebCredentialsKey, &credentials_, &size);
    enabled_ = result != ESP_ERR_NVS_NOT_FOUND;
    usable_ = result == ESP_OK && size == sizeof credentials_;
    size = sizeof prefixes_;
    if (nvs_get_str(nvs, PrefixesKey, prefixes_, &size) != ESP_OK) prefixes_[0] = 0;
}

bool WebAccess::enabled() const {
    std::lock_guard lock(mutex_);
    return enabled_;
}

bool WebAccess::store(const Credentials &value) {
    if (nvs_set_blob(nvs_, WebCredentialsKey, &value, sizeof value) != ESP_OK || nvs_commit(nvs_) != ESP_OK)
        return false;
    credentials_ = value;
    enabled_ = usable_ = true;
    esp_fill_random(temporaryKey_, sizeof temporaryKey_);
    temporarySeeded_ = true;
    ++revision_;
    return true;
}

WebAccess::Result WebAccess::setPassword(const char *password) {
    const auto size = std::strlen(password);
    if (size < 8 || size > PasswordBytes) return Result::Invalid;
    Credentials value{};
    esp_fill_random(value.salt, sizeof value.salt);
    esp_fill_random(value.key, sizeof value.key);
    const bool derived = derive(password, value.salt, value.verifier);
    std::lock_guard lock(mutex_);
    const bool ok = derived && store(value);
    mbedtls_platform_zeroize(&value, sizeof value);
    return ok ? Result::Ok : Result::Failed;
}

bool WebAccess::clearPassword() {
    std::lock_guard lock(mutex_);
    if (!clearWebCredentials(nvs_)) return false;
    mbedtls_platform_zeroize(&credentials_, sizeof credentials_);
    mbedtls_platform_zeroize(temporaryKey_, sizeof temporaryKey_);
    enabled_ = usable_ = temporarySeeded_ = false;
    ++revision_;
    return true;
}

WebAccess::Result WebAccess::login(const char *password, bool persistent, Cookie &cookie) {
    uint8_t salt[16];
    uint32_t revision;
    {
        std::lock_guard lock(mutex_);
        const auto now = esp_timer_get_time();
        if (now < nextLogin_) return Result::Limited;
        nextLogin_ = now + 2000000;
        if (!usable_) return Result::Invalid;
        std::memcpy(salt, credentials_.salt, sizeof salt);
        revision = revision_;
    }
    uint8_t verifier[32]{};
    const bool derived = derive(password, salt, verifier);
    std::lock_guard lock(mutex_);
    const bool ok = derived && revision == revision_ &&
                    mbedtls_ct_memcmp(verifier, credentials_.verifier, sizeof verifier) == 0;
    mbedtls_platform_zeroize(verifier, sizeof verifier);
    if (!ok) return Result::Invalid;

    uint8_t nonce[16];
    esp_fill_random(nonce, sizeof nonce);
    // Seed on the first login while the radio is active. Rotations also seed it.
    if (!temporarySeeded_) {
        esp_fill_random(temporaryKey_, sizeof temporaryKey_);
        temporarySeeded_ = true;
    }
    Token value{};
    value[0] = '1';
    value[1] = persistent ? 'p' : 't';
    encode(nonce, sizeof nonce, value.data() + 2);
    if (!sign(persistent ? credentials_.key : temporaryKey_, value)) return Result::Failed;
    renew(value, cookie);
    return Result::Ok;
}

WebAccess::Token WebAccess::token(httpd_req_t *req) const {
    char header[512];
    if (httpd_req_get_hdr_value_str(req, "Cookie", header, sizeof header) != ESP_OK) return {};
    std::string_view text(header);
    constexpr std::string_view name(CookieName);
    while (!text.empty()) {
        const auto end = text.find(';');
        auto pair = text.substr(0, end);
        const auto first = pair.find_first_not_of(' ');
        if (first != std::string_view::npos) pair.remove_prefix(first);
        if (pair.substr(0, name.size()) == name && pair.size() == name.size() + PayloadSize + MacSize * 2) {
            Token result{};
            std::memcpy(result.data(), pair.data() + name.size(), PayloadSize + MacSize * 2);
            return result;
        }
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
    return {};
}

bool WebAccess::session(const Token &value) const {
    std::lock_guard lock(mutex_);
    if (!usable_ || value[0] != '1' || (value[1] != 'p' && (value[1] != 't' || !temporarySeeded_))) return false;
    Token expected = value;
    return sign(value[1] == 'p' ? credentials_.key : temporaryKey_, expected) &&
           mbedtls_ct_memcmp(value.data() + PayloadSize, expected.data() + PayloadSize, MacSize * 2) == 0;
}

void WebAccess::renew(const Token &value, Cookie &cookie) {
    std::snprintf(cookie, sizeof cookie, "%s%s; Path=/; HttpOnly; SameSite=Strict%s", CookieName, value.data(),
                  value[1] == 'p' ? "; Max-Age=2592000" : "");
}

void WebAccess::signOut(const Token &value) {
    std::lock_guard lock(mutex_);
    if (value[0] && panelToken_ == value) ++signOutSequence_;
}

uint32_t WebAccess::trackPanel(const Token &value) {
    std::lock_guard lock(mutex_);
    panelToken_ = value;
    return signOutSequence_.load();
}

WebAccess::Result WebAccess::savePrefixes(const char *input) {
    PrefixText normalized{};
    size_t size = 0;
    std::string_view text(input);
    while (!text.empty()) {
        const auto line = nextLine(text);
        if (line.empty()) continue;
        Prefix prefix{};
        char address[INET6_ADDRSTRLEN];
        if (!parse(line, prefix) || !inet_ntop(prefix.family, prefix.address, address, sizeof address))
            return Result::Invalid;
        for (char *letter = address; *letter; ++letter)
            if (*letter >= 'A' && *letter <= 'F') *letter = char(*letter - 'A' + 'a');
        const auto remaining = sizeof normalized - size;
        const int count = line.find('/') == std::string_view::npos
            ? std::snprintf(normalized + size, remaining, "%s\n", address)
            : std::snprintf(normalized + size, remaining, "%s/%u\n", address, unsigned(prefix.bits));
        if (count < 0 || size_t(count) >= sizeof normalized - size) return Result::Invalid;
        size += count;
    }
    std::lock_guard lock(mutex_);
    if (std::strcmp(normalized, prefixes_) == 0) return Result::Ok;
    if (nvs_set_str(nvs_, PrefixesKey, normalized) != ESP_OK || nvs_commit(nvs_) != ESP_OK) return Result::Failed;
    std::memcpy(prefixes_, normalized, size + 1);
    ++revision_;
    return Result::Ok;
}

void WebAccess::prefixText(PrefixText &out) const {
    std::lock_guard lock(mutex_);
    std::strcpy(out, prefixes_);
}

bool WebAccess::allowsPeer(int socket) const {
    std::lock_guard lock(mutex_);
    return allowed(prefixes_, socket);
}

bool WebAccess::allowsRaw(int socket) const {
    std::lock_guard lock(mutex_);
    return !enabled_ || allowed(prefixes_, socket);
}
}
