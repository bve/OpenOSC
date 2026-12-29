#include "file_portal.hpp"
#include "portal.hpp"
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <sys/socket.h>

namespace openosc::companion {
namespace {
using files::Operation;
using files::Status;

class Session {
public:
    explicit Session(FileMailbox &mailbox) : mailbox_(mailbox) { mailbox_.active(true); }
    ~Session() {
        if (answered_) {
            Frame reply;
            mailbox_.call(Operation::Close, nullptr, 0, reply);
        }
        mailbox_.active(false);
    }
    Status call(Operation op, const uint8_t *bytes = nullptr, unsigned size = 0) {
        return exchange(op, bytes, size, reply_);
    }
    Status read(FileMailbox::ReadBatch &batch) {
        return mailbox_.read(batch);
    }
    bool receive(httpd_req_t *req, void *out, size_t size) const {
        auto *bytes = static_cast<char *>(out);
        while (size) {
            if (!mailbox_.online()) return false;
            const int got = httpd_req_recv(req, bytes, size);
            if (got <= 0) return false;
            size -= got;
            bytes += got;
        }
        return true;
    }
    Status path(httpd_req_t *req, size_t &left, unsigned slot) {
        uint8_t header[2];
        if (left < sizeof header || !receive(req, header, sizeof header)) return Status::Invalid;
        const unsigned size = unsigned(header[0]) | unsigned(header[1]) << 8;
        if (!size || size >= files::PathBytes || left - sizeof header < size) return Status::Invalid;
        left -= sizeof header + size;
        unsigned processed = 0;
        while (processed < size) {
            uint8_t data[files::Chunk];
            const unsigned take = std::min<unsigned>(sizeof data - 1, size - processed);
            data[0] = slot | (processed ? 0 : 128);
            if (!receive(req, data + 1, take)) return Status::Invalid;
            const auto result = call(Operation::Path, data, take + 1);
            if (result != Status::Ok) return result;
            processed += take;
        }
        return Status::Ok;
    }
    const Frame &reply() const { return reply_; }
    bool received() const { return received_; }
private:
    template<class Reply>
    Status exchange(Operation op, const uint8_t *bytes, unsigned size, Reply &reply) {
        received_ = mailbox_.call(op, bytes, size, reply) && reply.size >= 2;
        if (!received_) return Status::Busy;
        answered_ = true;
        return Status(reply.data[1]);
    }
    FileMailbox &mailbox_;
    Frame reply_{};
    bool answered_ = false, received_ = false;
};

esp_err_t error(httpd_req_t *req, Status result) {
    const char *code = "500 Internal Server Error";
    const char *message = "SPI flash operation failed.";
    switch (result) {
    case Status::Invalid: code = "400 Bad Request"; message = "Invalid file path or request."; break;
    case Status::Missing: code = "404 Not Found"; message = "The file or folder was not found."; break;
    case Status::Busy: code = "503 Service Unavailable"; message = "Instrument or storage busy. End the local file operation or pause acquisition and retry."; break;
    case Status::Exists: code = "409 Conflict"; message = "A file or folder already uses this name."; break;
    case Status::Denied: code = "409 Conflict"; message = "The folder must be empty, or the item is read-only."; break;
    case Status::Full: code = "507 Insufficient Storage"; message = "SPI flash is full."; break;
    case Status::InvalidImage: code = "422 Unprocessable Content"; message = "The file is not a valid firmware image for this instrument."; break;
    case Status::InstallUnsupported: code = "409 Conflict"; message = "The instrument's Recovery does not support installation on request."; break;
    default: break;
    }
    httpd_resp_set_status(req, code);
    return httpd_resp_sendstr(req, message);
}

esp_err_t sendLinkSession(httpd_req_t *req, unsigned session) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%08x", session);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, text);
}

esp_err_t list(httpd_req_t *req, Session &session) {
    const auto opened = session.call(Operation::List);
    if (opened != Status::Ok) return error(req, opened);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    if (httpd_resp_sendstr_chunk(req, "[") != ESP_OK) return ESP_FAIL;
    bool first = true;
    for (;;) {
        const auto result = session.call(Operation::Next);
        if (result == Status::End) break;
        if (result == Status::Skip) continue;
        const auto &reply = session.reply();
        if (result != Status::Ok || reply.size < 9) return ESP_FAIL;
        const bool directory = reply.data[2] != 0;
        const unsigned long size = get32(reply.data + 3);
        const unsigned length = reply.data[7];
        char name[256];
        unsigned have = reply.size - 8;
        if (have > length) return ESP_FAIL;
        std::memcpy(name, reply.data + 8, have);
        while (have < length) {
            const uint8_t offset = have;
            if (session.call(Operation::Name, &offset, 1) != Status::Ok || reply.size <= 2 ||
                unsigned(reply.size - 2) > length - have) return ESP_FAIL;
            std::memcpy(name + have, reply.data + 2, reply.size - 2);
            have += reply.size - 2;
        }
        // FatFs forbids ASCII control characters and quotes in names. Escape any unusual on-disk bytes.
        char row[2 * sizeof name + 64];
        size_t at = 0;
        if (!first) row[at++] = ',';
        row[at++] = '[';
        row[at++] = '"';
        for (unsigned i = 0; i < length; ++i) {
            const char ch = name[i];
            if (ch == '"' || ch == '\\') row[at++] = '\\';
            row[at++] = uint8_t(ch) < ' ' ? '?' : ch;
        }
        std::snprintf(row + at, sizeof row - at, "\",%s,%lu]", directory ? "true" : "false", size);
        if (httpd_resp_sendstr_chunk(req, row) != ESP_OK) return ESP_FAIL;
        first = false;
    }
    if (httpd_resp_sendstr_chunk(req, "]") != ESP_OK) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, nullptr);
}

esp_err_t download(httpd_req_t *req, Session &session) {
    const auto opened = session.call(Operation::Download);
    if (opened != Status::Ok) return error(req, opened);
    if (session.reply().size != 6) return ESP_FAIL;
    uint32_t left = get32(session.reply().data + 2);
    char fileSize[11];
    std::snprintf(fileSize, sizeof fileSize, "%lu", static_cast<unsigned long>(left));
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "X-OpenOSC-File-Size", fileSize);
    const uint32_t total = left;
    bool extended = true;
    constexpr unsigned BatchBytes = 4096;
    std::unique_ptr<uint8_t[]> buffer(left ? new (std::nothrow) uint8_t[std::min<uint32_t>(left, BatchBytes)] : nullptr);
    if (left && !buffer) return error(req, Status::Busy);
    while (left) {
        const unsigned limit = std::min<uint32_t>(left, BatchBytes);
        FileMailbox::ReadBatch batch{buffer.get(), total - left, limit, extended};
        auto result = session.read(batch);
        if (result == Status::Invalid && extended && left == total && !batch.bytes) {
            // A legacy instrument rejects the arguments without reading any file bytes.
            extended = batch.extended = false;
            result = session.read(batch);
        }
        if (result != Status::Ok || !batch.bytes) return ESP_FAIL;
        if (httpd_resp_send_chunk(req, reinterpret_cast<const char *>(buffer.get()), batch.bytes) != ESP_OK)
            return ESP_FAIL;
        left -= batch.bytes;
    }
    return httpd_resp_sendstr_chunk(req, nullptr);
}
std::atomic<unsigned> uploadId{0}, acceptedBytes{0};
std::atomic<unsigned> uploadWorkers{0};
constexpr unsigned UploadBatchBytes = 4096;

struct UploadPipeline {
    httpd_req_t *request;
    const Session &session;
    uint8_t *const buffers;
    size_t left;
    std::mutex mutex{};
    std::condition_variable changed{};
    unsigned sizes[2]{};
    unsigned queued = 0; // Includes the writer's buffer until its acknowledgment arrives.
    Status readResult = Status::Ok;
    bool stop = false, readDone = false;

    void read() {
        unsigned slot = 0;
        while (left) {
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return stop || queued < 2; });
                if (stop) break;
            }
            const unsigned take = std::min<size_t>(UploadBatchBytes, left);
            if (!session.receive(request, buffers + slot * UploadBatchBytes, take)) {
                std::lock_guard lock(mutex);
                readResult = Status::Io;
                break;
            }
            left -= take;

            std::lock_guard lock(mutex);
            if (stop) break;
            sizes[slot] = take;
            ++queued;
            slot ^= 1;
            changed.notify_one();
        }
        std::lock_guard lock(mutex);
        readDone = true;
        changed.notify_one();
    }
};

Status upload(httpd_req_t *req, Session &session, size_t left) {
    const auto capacity = std::min<size_t>(left, 2 * UploadBatchBytes);
    std::unique_ptr<uint8_t[]> buffers(capacity ? new (std::nothrow) uint8_t[capacity] : nullptr);
    if (capacity && !buffers) return Status::Busy;
    uint8_t length[4];
    put32(length, left);
    auto result = session.call(Operation::Upload, length, sizeof length);
    if (result == Status::Exists) {
        // Closing with unread request bytes can turn the HTTP 409 into a TCP reset.
        uint8_t discard[512];
        while (left) {
            const auto take = std::min(left, sizeof discard);
            if (!session.receive(req, discard, take)) return Status::Io;
            left -= take;
        }
        return result;
    }
    if (result != Status::Ok) return result;
    if (!left) return session.call(Operation::Commit);

    UploadPipeline pipeline{req, session, buffers.get(), left};
    if (xTaskCreate([](void *arg) {
        static_cast<UploadPipeline *>(arg)->read();
        vTaskDelete(nullptr);
    }, "upload-reader", 4096, &pipeline, 5, nullptr) != pdPASS) return Status::Busy;

    unsigned slot = 0;
    std::unique_lock lock(pipeline.mutex);
    for (;;) {
        if (!pipeline.queued && !pipeline.readDone) {
            pipeline.changed.wait(lock, [&] { return pipeline.queued || pipeline.readDone; });
        }
        if (pipeline.readResult != Status::Ok || !pipeline.queued) {
            result = pipeline.readResult;
            break;
        }
        const unsigned take = pipeline.sizes[slot];
        lock.unlock();
        result = session.call(Operation::Write, buffers.get() + slot * UploadBatchBytes, take);
        lock.lock();
        if (result != Status::Ok) {
            pipeline.stop = true;
            if (!pipeline.readDone) {
                // Wake a blocked recv while keeping the socket's write side available for the error response.
                shutdown(httpd_req_to_sockfd(req), SHUT_RD);
                pipeline.changed.notify_one();
            }
            break;
        }
        acceptedBytes.fetch_add(take);
        --pipeline.queued;
        slot ^= 1;
        pipeline.changed.notify_one();
    }

    // Join before closing the session or releasing the async request and buffers.
    pipeline.changed.wait(lock, [&] { return pipeline.readDone; });
    lock.unlock();
    if (result != Status::Ok) return result;
    return session.call(Operation::Commit);
}
}

bool uploadPending() { return uploadWorkers.load() != 0; }

esp_err_t serveFiles(httpd_req_t *req, FileMailbox &mailbox) {
    char action[16];
    if (httpd_req_get_hdr_value_str(req, "X-OpenOSC-Operation", action, sizeof action) != ESP_OK)
        return error(req, Status::Invalid);
    if (!std::strcmp(action, "link"))
        return req->content_len ? error(req, Status::Invalid) : sendLinkSession(req, mailbox.linkSession());
    if (!std::strcmp(action, "progress")) {
        const unsigned id = uploadId.load();
        if (req->content_len || !id) return error(req, Status::Missing);
        char text[32];
        std::snprintf(text, sizeof text, "%u:%u", id, acceptedBytes.load());
        return httpd_resp_sendstr(req, text);
    }
    if (!mailbox.online() || uploadId.load() || mailbox.active()) return error(req, Status::Busy);
    if (!std::strcmp(action, "upload")) {

        char id[12];
        unsigned value = 0;
        const auto header = httpd_req_get_hdr_value_str(req, "X-Upload-ID", id, sizeof id);
        if (header == ESP_OK) {
            for (const char *p = id; *p; ++p) {
                if (*p < '0' || *p > '9') return error(req, Status::Invalid);
                const unsigned digit = *p - '0';
                if (value > (UINT32_MAX - digit) / 10) return error(req, Status::Invalid);
                value = value * 10 + digit;
            }
            if (!value) return error(req, Status::Invalid);
        } else if (header != ESP_ERR_NOT_FOUND) {
            return error(req, Status::Invalid);
        }
        acceptedBytes = 0;
        uploadId = value;
        ++uploadWorkers;
        httpd_req_t *async;
        if (!mailbox.online() || httpd_req_async_handler_begin(req, &async) != ESP_OK) {
            uploadId = 0;
            --uploadWorkers;
            return error(req, Status::Busy);
        }
        mailbox.active(true);
        if (xTaskCreate([](void *arg) {
            auto *request = static_cast<httpd_req_t *>(arg);
            auto &files = static_cast<Portal *>(request->user_ctx)->files();
            Status result;
            {
                Session session(files);
                size_t left = request->content_len;
                result = session.path(request, left, 0);
                if (result == Status::Ok) result = upload(request, session, left);
                uploadId = 0; // Clear progress before Session releases the file slot.
            }
            // The browser can request the next file as soon as it receives the response.
            if (files.online() && result == Status::Ok) {
                httpd_resp_sendstr(request, "OK");
            } else if (files.online() && result == Status::Exists) {
                error(request, result);
            } else {
                if (files.online()) {
                    httpd_resp_set_hdr(request, "Connection", "close");
                    error(request, result);
                }
                // Leave socket cleanup to the server after relinquishing the async request.
                shutdown(httpd_req_to_sockfd(request), SHUT_RDWR);
            }
            httpd_req_async_handler_complete(request);
            --uploadWorkers;
            vTaskDelete(nullptr);
        }, "file-upload", 6144, async, 5, nullptr) != pdPASS) {
            httpd_resp_set_hdr(async, "Connection", "close");
            error(async, Status::Busy);
            shutdown(httpd_req_to_sockfd(async), SHUT_RDWR);
            httpd_req_async_handler_complete(async);
            mailbox.active(false);
            uploadId = 0;
            --uploadWorkers;
        }
        return ESP_OK;
    }
    const bool scopeState = !std::strcmp(action, "scope-state");
    if (scopeState || !std::strcmp(action, "scope-stop")) {
        if (req->content_len) return error(req, Status::Invalid);
        mailbox.active(true);
        Frame reply;
        const bool received = mailbox.call(scopeState ? Operation::ScopeState : Operation::ScopeStop, nullptr, 0, reply);
        mailbox.active(false);
        if (!received || reply.size < 2) return error(req, Status::Busy);
        const auto result = Status(reply.data[1]);
        if (result != Status::Ok) return error(req, result);
        if (reply.size != 3) return error(req, Status::Io);
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        switch (files::ScopeState(reply.data[2])) {
        case files::ScopeState::Inactive: return httpd_resp_sendstr(req, "inactive");
        case files::ScopeState::Stopped: return httpd_resp_sendstr(req, "stopped");
        case files::ScopeState::Running: return httpd_resp_sendstr(req, "running");
        }
        return error(req, Status::Io);
    }
    Session session(mailbox);
    size_t left = req->content_len;
    if (const auto result = session.path(req, left, 0); result != Status::Ok) return error(req, result);
    if (!std::strcmp(action, "list") && !left) return list(req, session);
    if (!std::strcmp(action, "download") && !left) return download(req, session);
    Status result = Status::Invalid;
    if (!left && !std::strcmp(action, "check-install")) {
        const auto linkSession = mailbox.linkSession();
        result = session.call(Operation::CheckInstall);
        if (result == Status::Ok) {
            if (session.reply().size != 6) return error(req, Status::Io);
            char response[48];
            std::snprintf(response, sizeof response, "{\"link\":\"0x%08x\",\"ticket\":%u}",
                          linkSession, unsigned(get32(session.reply().data + 2)));
            httpd_resp_set_type(req, "application/json");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");
            return httpd_resp_sendstr(req, response);
        }
        if (result == Status::Invalid) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "Check that the instrument application supports wireless installation. "
                                           "Hold F2 at startup to install it through Recovery.");
        }
    } else if (!std::strcmp(action, "install")) {
        uint8_t ticket[4];
        if (left != sizeof ticket || !session.receive(req, ticket, sizeof ticket)) return error(req, Status::Invalid);
        result = session.call(Operation::Install, ticket, sizeof ticket);
        if (!session.received()) {
            // The request may already have reached the instrument even if its reply was lost.
            httpd_resp_set_status(req, "202 Accepted");
            return httpd_resp_send(req, nullptr, 0);
        }
    } else if (!std::strcmp(action, "rename")) {
        result = session.path(req, left, 1);
        if (result == Status::Ok) result = left ? Status::Invalid : session.call(Operation::Rename);
    } else if (!left && !std::strcmp(action, "mkdir")) result = session.call(Operation::MakeDirectory);
    else if (!left && !std::strcmp(action, "remove")) result = session.call(Operation::Remove);
    if (result != Status::Ok) return error(req, result);
    return httpd_resp_sendstr(req, "OK");
}
}
