#include "module_update.hpp"
#include "online.hpp"
#include "ota/boot.hpp"
#include "ota/staged.hpp"
#include "ota/web_network.hpp"
#include "target.hpp"
#include "esp_app_desc.h"
#include "esp_flash.h"
#include "esp_flash_internal.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_rom_crc.h"
#include "nvs.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

namespace openosc::companion {
namespace {
using files::Operation;
using files::Status;
using module_update::Header;
// Whether the last online check was the device's own (not the web page's): the device offers what it found, also
// after its restart, which switches this module off: kept in the NVS.
int8_t deviceAsked = -1; // -1: not read yet.
bool asked() {
    if (deviceAsked < 0) {
        uint8_t value = 0;
        nvs_handle_t nvs;
        if (nvs_open("update", NVS_READONLY, &nvs) == ESP_OK) {
            nvs_get_u8(nvs, "asked", &value);
            nvs_close(nvs);
        }
        deviceAsked = value != 0;
    }
    return deviceAsked;
}
void ask(bool value) {
    if (asked() == value) return;
    deviceAsked = value;
    nvs_handle_t nvs;
    if (nvs_open("update", NVS_READWRITE, &nvs) != ESP_OK) return;
    nvs_set_u8(nvs, "asked", value);
    nvs_commit(nvs);
    nvs_close(nvs);
}
using module_update::Request;

// One file of the instrument, read in order over the link, in a session of its own.
class Reader {
public:
    Reader(FileMailbox &mailbox, TickType_t wait) : mailbox_(mailbox), claimed_(mailbox.claim(wait)) {
        if (claimed_) mailbox_.active(true);
    }
    ~Reader() {
        if (!claimed_) return;
        if (answered_) call(Operation::Close);
        mailbox_.active(false);
        mailbox_.release();
    }
    Status call(Operation op, const uint8_t *data = nullptr, unsigned size = 0) {
        if (!claimed_ || !mailbox_.call(op, data, size, reply_, true) || reply_.size < 2) return Status::Busy;
        answered_ = true;
        return Status(reply_.data[1]);
    }
    Status open(uint32_t &size) {
        uint8_t path[files::Chunk];
        const unsigned length = sizeof module_update::File - 1;
        static_assert(sizeof module_update::File < sizeof path);
        path[0] = 128; // Slot 0, its first part.
        std::memcpy(path + 1, module_update::File, length);
        auto result = call(Operation::Path, path, length + 1);
        if (result == Status::Ok) result = call(Operation::Download);
        if (result == Status::Ok && reply_.size != 6) result = Status::Io;
        if (result == Status::Ok) size = get32(reply_.data + 2);
        used_ = have_ = 0;
        return result;
    }
    bool read(void *out, size_t bytes) {
        auto *to = static_cast<uint8_t *>(out);
        while (bytes) {
            if (used_ == have_) {
                if (call(Operation::Read) != Status::Ok || reply_.size <= 2) return false;
                used_ = 2;
                have_ = reply_.size;
            }
            const size_t take = std::min<size_t>(bytes, have_ - used_);
            std::memcpy(to, reply_.data + used_, take);
            to += take; used_ += take; bytes -= take;
        }
        return true;
    }
private:
    FileMailbox &mailbox_;
    const bool claimed_;
    Frame reply_{};
    unsigned used_ = 0, have_ = 0;
    bool answered_ = false;
};

// The deflate from a source read in order (the file or the link), behind the header it must repeat, into
// the slot at offset, each sector erased just before it is written; then the record Recovery looks for.
template <typename Source>
bool stage(Source &source, const esp_partition_t *slot, size_t offset, size_t record, const Header &h,
           std::atomic<uint8_t> &percent) {
    Header again{};
    if (!source.read(&again, sizeof again) || std::memcmp(&again, &h, sizeof h)) return false;
    const size_t sector = slot->erase_size;
    uint8_t bytes[512];
    uint32_t crc = 0;
    for (uint32_t at = 0; at < h.packed;) {
        const size_t take = std::min<size_t>(sizeof bytes, h.packed - at);
        if (!source.read(bytes, take) ||
            ((offset + at) % sector == 0 && esp_partition_erase_range(slot, offset + at, sector) != ESP_OK) ||
            esp_partition_write(slot, offset + at, bytes, take) != ESP_OK) return false;
        crc = esp_rom_crc32_le(crc, bytes, take);
        at += take;
        percent = uint8_t(uint64_t(at) * 100 / h.packed);
    }
    ota::Staged s{ota::StagedMagic, uint32_t(offset), h.packed, h.application, crc, 0};
    s.check = ota::stagedCheck(s);
    return crc == h.crc && esp_partition_write(slot, record, &s, sizeof s) == ESP_OK;
}

bool usable(const Header &h) { return h.magic == module_update::Magic && h.chip == ChipId && h.packed; }
// Offered when it differs from the running version, from a file or online: it may go back (another channel,
// a downgrade), which the instrument and the web page ask about first.
bool other(const Header &h) { return strncmp(h.version, esp_app_get_description()->version, module_update::VersionBytes); }
}

bool ModuleUpdate::handle(const Frame &request, Frame &reply, uint32_t now) {
    if (!request.size) return false;
    if (request.data[0] == Request::Query) {
        if (request.size == 2 || request.size > 3 + module_update::VersionBytes) return false;
        if (request.size >= 3) model_ = uint16_t(request.data[1] | request.data[2] << 8);
        if (request.size > 3) {
            std::memcpy(device_, request.data + 3, request.size - 3);
            device_[request.size - 3] = 0;
        }
        if (recheck_ && this->request(Request::CheckOnline, false)) recheck_ = false;
        const auto state = state_.load();
        const bool due = !checked_ || now - checkedAt_ >= 10000;
        if ((state == State::Unknown || state == State::Failed) && due && rechecks_ < 6 && model_.load() && asked()) {
            ++rechecks_; // Started again with the device: its check again, a few times while Wi-Fi comes up.
            checked_ = true;
            checkedAt_ = now;
            start(State::CheckingOnline, Job::CheckOnline);
        } else if ((state == State::Unknown || state == State::None || state == State::Failed ||
                    state == State::Available) && due) { // A file can arrive, or go, at any time.
            checked_ = true;
            checkedAt_ = now;
            start(state == State::Available ? state : State::Checking, Job::CheckFile);
        }
    } else if (request.data[0] == Request::SetChannel) {
        auto links = online::load();
        if (request.size != 2 || request.data[1] >= module_update::ChannelCount) return false;
        const bool changed = links.channel != online::Channel(request.data[1]);
        links.channel = online::Channel(request.data[1]);
        if (!online::save(links)) return false;
        if (changed) recheck_ = !this->request(Request::CheckOnline, false); // The new channel's versions, shown at once.
    } else if (request.size != 1 || !this->request(Request(request.data[0]), true)) {
        return false;
    }
    reply.data[1] = uint8_t(state_.load()) | (online_ ? module_update::OnlineFlag : 0);
    reply.data[2] = percent_.load();
    reply.data[3] = uint8_t(online::channel());
    const auto length = strnlen(header_.version, module_update::VersionBytes);
    std::memcpy(reply.data + 4, header_.version, length);
    reply.data[4 + length] = 0;
    const char *running = esp_app_get_description()->version;
    const auto runningLength = strnlen(running, module_update::VersionBytes);
    std::memcpy(reply.data + 5 + length, running, runningLength);
    reply.data[5 + length + runningLength] = 0;
    reply.data[6 + length + runningLength] = asked() ? module_update::AskedFlag : 0;
    reply.size = 7 + length + runningLength;
    return true;
}

bool ModuleUpdate::ownLink(const Frame &request, Frame &reply) {
    using module_update::LinkBytes, module_update::LinkPiece, module_update::LinkSet, module_update::LinkLast;
    if (request.size < 2 || (request.data[0] & ~(1 | LinkSet | LinkLast))) return false;
    auto links = online::load();
    char *link = request.data[0] & 1 ? links.module : links.firmware;
    const unsigned offset = request.data[1];
    if (!(request.data[0] & LinkSet)) {
        const unsigned length = strnlen(link, LinkBytes);
        if (request.size != 2 || offset > length) return false;
        const unsigned piece = std::min(length - offset, LinkPiece);
        reply.data[1] = uint8_t(length);
        std::memcpy(reply.data + 2, link + offset, piece);
        reply.size = 2 + piece;
        return true;
    }
    const unsigned piece = request.size - 2;
    if (!offset) stagedLength_ = 0;
    if (offset != stagedLength_ || offset + piece > LinkBytes) return false;
    std::memcpy(staged_ + offset, request.data + 2, piece);
    stagedLength_ = uint8_t(offset + piece);
    reply.data[1] = stagedLength_;
    reply.size = 2;
    if (!(request.data[0] & LinkLast)) return true;
    staged_[stagedLength_] = 0;
    if (*staged_ && std::strncmp(staged_, "https://", 8)) return false; // As the web page: what installs must not change on the way.
    const bool changed = std::strcmp(link, staged_) != 0;
    std::memcpy(link, staged_, stagedLength_ + 1u);
    if (!online::save(links)) return false;
    if (changed && links.channel == online::Channel::Custom) recheck_ = !this->request(Request::CheckOnline, false);
    return true;
}

bool ModuleUpdate::request(Request request, bool device) {
    switch (request) {
    case Request::Install:
        if (state_.load() != State::Available || !start(State::Staging, Job::Install)) return false;
        ask(false);
        return true;
    case Request::CheckOnline:
        if (busy_.load()) return false;
        ask(device); // Before the check, whose end may clear it.
        return start(State::CheckingOnline, Job::CheckOnline);
    case Request::FetchFirmware: // The device's update, from the device or the web page: the module's follows it.
        if (!start(State::Fetching, Job::Fetch)) return false;
        ask(device);
        return true;
    default: return false;
    }
}

bool ModuleUpdate::start(State state, Job job) {
    if (busy_.exchange(true)) return false; // One job at a time, from the link or the web page.
    job_ = job;
    const auto previous = state_.exchange(state);
    percent_ = 0;
    // A TLS handshake needs more stack than the jobs on the file. Below the UART loop: a download would
    // otherwise keep it from answering the instrument (whose progress then stands still).
    if (xTaskCreate(task, "module_update", job == Job::CheckFile ? 4096 : 8192, this, tskIDLE_PRIORITY, nullptr) == pdPASS)
        return true;
    state_ = previous;
    busy_ = false;
    return false;
}

void ModuleUpdate::task(void *self) {
    auto &update = *static_cast<ModuleUpdate *>(self);
    switch (update.job_) {
    case Job::CheckFile: update.check(); break;
    case Job::CheckOnline: update.checkOnline(); break;
    case Job::Install: update.install(); break;
    case Job::Fetch: update.fetch(); break;
    }
    update.busy_ = false;
    vTaskDelete(nullptr);
}

void ModuleUpdate::check() {
    Header header{};
    uint32_t size = 0;
    Status opened;
    bool read = false;
    {
        Reader file(files_, 0); // A web file operation goes first: checked again later.
        opened = file.open(size);
        read = opened == Status::Ok && file.read(&header, sizeof header);
    }
    // Without a file the online version found stays offered.
    const State idle = online_ && usable(header_) && other(header_) ? State::Available : State::None;
    if (opened == Status::Missing) { state_ = idle; return; }
    if (!read) { state_ = idle == State::Available ? idle : State::Unknown; return; } // Busy: asked again later.
    // A file for another chip or version only: one for this application is not offered.
    const bool fits = usable(header) && size == sizeof header + header.packed;
    if (fits && other(header)) {
        header_ = header;
        online_ = false;
        state_ = State::Available;
        return;
    }
    if (fits) { // Installed: the file is done with.
        Reader file(files_, pdMS_TO_TICKS(5000));
        uint8_t path[files::Chunk];
        path[0] = 128;
        std::memcpy(path + 1, module_update::File, sizeof module_update::File - 1);
        if (file.call(Operation::Path, path, sizeof module_update::File) == Status::Ok) file.call(Operation::Remove);
    }
    state_ = idle;
}

// Only the header of the online file: its version tells whether the release or dev build is new.
void ModuleUpdate::checkOnline() {
    char url[online::UrlBytes];
    Header header{};
    online::HttpFile file;
    if (!online::moduleUrl(online::load(), model_, url) || !file.open(url, sizeof header - 1) ||
        file.size() < sizeof header || !file.read(&header, sizeof header) || !usable(header)) {
        if (online_) { header_ = {}; online_ = false; } // Not the last channel's versions as if just found.
        onlineFailed_ = true;
        state_ = State::Failed;
        return;
    }
    header_ = header; // Its version also tells the instrument whether its own firmware is current.
    online_ = true;
    onlineFailed_ = false;
    state_ = other(header) ? State::Available : State::None;
    if (state_ == State::None) ask(false); // Nothing to offer after a restart.
}

void ModuleUpdate::install() {
    if (!ota::recoveryStages()) { state_ = State::Failed; return; } // Its web page says to install the newer Recovery.
    const auto *slot = ota::companion();
    esp_partition_pos_t position{slot ? slot->address : 0, slot ? slot->size : 0};
    esp_image_metadata_t running{};
    const size_t sector = slot ? slot->erase_size : 0;
    const size_t record = slot ? slot->size - sector : 0;
    const auto &h = header_;
    const size_t offset = h.packed < record ? (record - h.packed) / sector * sector : 0;
    // The deflate goes above the running image and Recovery's output stays below it. The running slot is a
    // dangerous write region for the flash driver: allowed while staging, as esp_ota_begin does for the
    // bootloader, since the area lies above the running image.
    esp_flash_set_dangerous_write_protection(esp_flash_default_chip, false);
    bool staged = slot && esp_ota_get_running_partition() == slot && sector &&
                  esp_image_get_metadata(&position, &running) == ESP_OK &&
                  offset >= running.image_len && h.application <= offset &&
                  esp_partition_erase_range(slot, record, sector) == ESP_OK;
    if (staged && online_) {
        char url[online::UrlBytes];
        online::HttpFile file;
        staged = online::moduleUrl(online::load(), model_, url) && file.open(url) &&
                 file.size() == sizeof h + h.packed && stage(file, slot, offset, record, h, percent_);
    } else if (staged) {
        Reader file(files_, pdMS_TO_TICKS(5000));
        uint32_t size = 0;
        staged = file.open(size) == Status::Ok && size == sizeof h + h.packed && stage(file, slot, offset, record, h, percent_);
    }
    if (!staged || !ota::selectRecovery()) {
        if (slot) esp_partition_erase_range(slot, record, sector);
        esp_flash_set_dangerous_write_protection(esp_flash_default_chip, true);
        state_ = State::Failed;
        return;
    }
    esp_flash_set_dangerous_write_protection(esp_flash_default_chip, true);
    // Back on the same network once Recovery installed it, as after an update from the web page.
    ota::WebNetwork network;
    if (ota::captureWebNetwork(network)) ota::saveWebNetwork(network);
    ota::restartOnNetwork();
}

// The instrument's firmware from its online link into /openosc/UPDATE under the link's file name, where
// the instrument offers to install it as after an upload from the web page.
void ModuleUpdate::fetch() {
    char url[online::UrlBytes];
    online::HttpFile source;
    if (!online::firmwareUrl(online::load(), model_, url) || !source.open(url)) { state_ = State::Failed; return; }
    if (char *query = std::strchr(url, '?')) *query = 0;
    const char *name = std::strrchr(url, '/') + 1; // The link starts with http(s)://.
    char path[sizeof "/openosc/UPDATE/" + online::UrlBytes]; // The name comes from the link.
    const int length = std::snprintf(path, sizeof path, "/openosc/UPDATE/%s", name);
    bool ok = *name && length > 0 && unsigned(length) < sizeof path &&
              std::strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::strlen(name);
    std::unique_ptr<uint8_t[]> bytes(new (std::nothrow) uint8_t[1024]);
    Reader file(files_, pdMS_TO_TICKS(5000));
    uint8_t size[4];
    put32(size, source.size());
    // The path in parts of a frame each, as the web page sends it: a release's long file names fit too.
    for (unsigned at = 0, take; ok && bytes && at < unsigned(length); at += take) {
        take = std::min<unsigned>(files::Chunk - 1, unsigned(length) - at);
        bytes[0] = at ? 0 : 128;
        std::memcpy(bytes.get() + 1, path + at, take);
        ok = file.call(Operation::Path, bytes.get(), take + 1) == Status::Ok;
    }
    ok = ok && bytes && file.call(Operation::Upload, size, sizeof size) == Status::Ok;
    for (uint32_t at = 0; ok && at < source.size();) {
        const unsigned take = std::min<uint32_t>(1024, source.size() - at);
        ok = source.read(bytes.get(), take) && file.call(Operation::Write, bytes.get(), take) == Status::Ok;
        at += take;
        percent_ = uint8_t(uint64_t(at) * 100 / source.size());
    }
    ok = ok && file.call(Operation::Commit) == Status::Ok;
    // The module's update found before stays offered, for after the instrument's.
    state_ = !ok ? State::Failed : online_ && usable(header_) && other(header_) ? State::Available : State::None;
}
}
