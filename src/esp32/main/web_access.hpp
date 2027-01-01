#pragma once

#include "esp_http_server.h"
#include "nvs.h"
#include <array>
#include <atomic>
#include <mutex>

namespace openosc::companion {
class WebAccess {
public:
    static constexpr size_t PasswordBytes = 128;
    static constexpr size_t PrefixTextBytes = 1024;
    using PrefixText = char[PrefixTextBytes];
    using Token = std::array<char, 100>;
    using Cookie = char[192];
    enum class Result { Ok, Invalid, Limited, Failed };

    void load(nvs_handle_t nvs);
    bool enabled() const;
    uint32_t revision() const { return revision_.load(); }
    Result setPassword(const char *password);
    bool clearPassword();
    Result login(const char *password, bool persistent, Cookie &cookie);
    Token token(httpd_req_t *req) const;
    bool session(const Token &token) const;
    static void renew(const Token &token, Cookie &cookie);
    void signOut(const Token &token);
    uint32_t trackPanel(const Token &token);
    uint32_t signOutSequence() const { return signOutSequence_.load(); }
    Result savePrefixes(const char *input);
    void prefixText(PrefixText &out) const;
    bool allowsPeer(int socket) const;
    bool allowsRaw(int socket) const;

private:
    struct Credentials {
        uint8_t salt[16], verifier[32], key[32];
    };
    mutable std::mutex mutex_;
    nvs_handle_t nvs_ = 0;
    Credentials credentials_{};
    uint8_t temporaryKey_[32]{};
    bool enabled_ = false, usable_ = false, temporarySeeded_ = false;
    int64_t nextLogin_ = 0;
    PrefixText prefixes_{};
    std::atomic<uint32_t> revision_{0}, signOutSequence_{0};
    Token panelToken_{};
    bool store(const Credentials &credentials);
};
}
