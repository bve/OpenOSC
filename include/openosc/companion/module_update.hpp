#pragma once
#include <cstdint>
#include <cstring>

// The module's own update, from a file on the instrument or online. ModuleUpdate request {Query} asks for
// the state ({Query, model (2 bytes), firmware version} also gives the device's model, for the online links, and version), {Install}
// installs what was found, {CheckOnline} looks for the module file online, {FetchFirmware} loads the
// instrument's firmware file online into /openosc/UPDATE, {SetChannel, channel} picks the online links
// (Channel). The reply is {result, state, percent, channel, version, 0, the running version, 0, flags}; OnlineFlag in
// the state byte marks a version found online, AskedFlag in flags one the device's own check found (not the web page's).
// A module without it answers Failed.
// OwnLink, the Custom channel's links in pieces: request {link (0 the device's file, 1 the module's), offset} reads,
// reply {result, length, the link's bytes from offset}; request {link | LinkSet (| LinkLast), offset, bytes} writes
// from offset 0 on, and the piece with LinkLast saves it (empty or https:// only), reply {result, length}.
namespace openosc::companion::module_update {
inline constexpr char File[] = "/openosc/UPDATE/WIRELESS.OSM";
// The file: a Header, then the module application as raw deflate (tools/pack_module.py).
inline constexpr uint32_t Magic = 0x314D534F; // "OSM1"
inline constexpr unsigned VersionBytes = 32;
struct Header {
    uint32_t magic;
    uint16_t chip, reserved;
    uint32_t application, packed, crc; // Bytes of the application and of its deflate; CRC-32 of the deflate.
    char version[VersionBytes];        // The application's version, zero padded.
    uint8_t spare[12];
};
static_assert(sizeof(Header) == 64);
enum class State : uint8_t { Unknown, Checking, None, Available, Staging, Failed, Fetching, CheckingOnline };
enum Request : uint8_t { Query, Install, CheckOnline, FetchFirmware, SetChannel };
// The online links: presets for the model, or the user's own. PreRelease came later: the values stay as stored.
enum class Channel : uint8_t { Release, Dev, Custom, PreRelease };
inline constexpr uint8_t ChannelCount = 4;
// The order a key steps through them: Release, Pre-release, Dev build, Own links.
inline constexpr Channel nextChannel(Channel c) {
    return c == Channel::Release ? Channel::PreRelease : c == Channel::PreRelease ? Channel::Dev
         : c == Channel::Dev ? Channel::Custom : Channel::Release;
}
inline constexpr uint8_t OnlineFlag = 0x80, AskedFlag = 1;
inline constexpr unsigned LinkBytes = 191, LinkPiece = 100; // A link's characters at most; its bytes in one frame.
inline constexpr uint8_t LinkSet = 0x40, LinkLast = 0x80;

// Whether version a is newer than b, as the online update decides: x.y.z first, then a dev build of x.y.z
// after its release, then the dev build's date and number ("0.23.20-702s-dev.20261210.7"). Each is read up to
// VersionBytes characters; what it cannot read counts as 0.
inline void versionKey(const char *v, uint32_t (&key)[6]) {
    for (auto &k : key) k = 0;
    const char *end = v + strnlen(v, VersionBytes);
    const auto digits = [&](uint32_t &k) { bool any = false; for (; v < end && *v >= '0' && *v <= '9'; ++v) { k = k * 10 + uint32_t(*v - '0'); any = true; } return any; };
    for (unsigned i = 0; i < 3 && digits(key[i]) && v < end && *v == '.'; ++i) ++v;
    for (; v + 5 <= end && std::strncmp(v, "-dev.", 5); ++v) {}
    if (v + 5 > end) return;
    key[3] = 1;
    v += 5;
    if (digits(key[4]) && v < end && *v == '.') { ++v; digits(key[5]); }
}
inline bool newer(const char *a, const char *b) {
    uint32_t x[6], y[6];
    versionKey(a, x);
    versionKey(b, y);
    for (unsigned i = 0; i < 6; ++i) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}
// The Pre-release channel's tag: the first "tag_name" of GitHub's release list (newest first) that is a version,
// v and a digit (not dev-702s). Fed the reply in pieces as it comes; true once found.
class ReleaseTag {
public:
    bool feed(const char *data, size_t size) {
        for (size_t i = 0; i < size && !found_; ++i) step(data[i]);
        return found_;
    }
    const char *tag() const { return found_ ? tag_ : ""; }
private:
    static constexpr char Key[] = "\"tag_name\":"; // Then spaces and the opening quote (the API writes ": ").
    void step(char c) {
        if (inTag_) {
            if (c != '"' && length_ + 1u < sizeof tag_) { tag_[length_++] = c; return; }
            tag_[length_] = 0;
            found_ = c == '"' && tag_[0] == 'v' && tag_[1] >= '0' && tag_[1] <= '9';
            inTag_ = false;
            length_ = matched_ = 0;
        } else if (!Key[matched_]) {
            if (c == '"') inTag_ = true;
            else if (c != ' ') matched_ = 0;
        } else if (c == Key[matched_]) ++matched_;
        else matched_ = c == Key[0];
    }
    char tag_[48]{};
    uint8_t length_ = 0, matched_ = 0;
    bool inTag_ = false, found_ = false;
};
}
