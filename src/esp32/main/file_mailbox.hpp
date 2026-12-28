#pragma once
#include "openosc/companion/file_wire.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <algorithm>
#include <atomic>

namespace openosc::companion {
// The HTTP server is the sole requester. The UART loop only exchanges queued frames.
class FileMailbox {
public:
    FileMailbox() : mutex_(xSemaphoreCreateMutexStatic(&storage_)) {}
    bool active() const { return active_.load(); }
    void active(bool value) { active_ = value; }
    bool online() const { return online_.load(); }
    void online(bool value) {
        Lock lock(mutex_);
        online_ = value;
        if (!value && waiter_) xTaskNotifyGive(waiter_);
    }
    void seedLinkSessions(unsigned seed) { nextLinkSession_ = seed; }
    void instrumentHello() {
        // Zero means the instrument has yet to send a Hello.
        if (!nextLinkSession_) ++nextLinkSession_;
        linkSession_.store(nextLinkSession_++);
    }
    unsigned linkSession() const { return linkSession_.load(); }
    struct ReadBatch {
        uint8_t *buffer;
        uint32_t offset;
        unsigned capacity;
        bool extended;
        unsigned bytes = 0;
    };
    files::Status read(ReadBatch &batch) {
        Frame reply;
        if (!call(files::Operation::Read, nullptr, 0, reply, &batch)) return files::Status::Busy;
        return files::Status(reply.data[1]);
    }
    template<class Reply>
    bool call(files::Operation op, const uint8_t *data, unsigned size, Reply &reply, ReadBatch *batch = nullptr) {
        if (!online_ || (op != files::Operation::Write && size > files::Chunk)) return false;
        {
            Lock lock(mutex_);
            if (!online_) return false;
            waiter_ = xTaskGetCurrentTaskHandle();
            const unsigned take = std::min(size, files::Chunk);
            remaining_ = size - take;
            next_ = remaining_ ? data + take : nullptr;
            reply_.size = 0;
            readBatch_ = batch;
            if (batch) queueRead();
            else queue(op, data, take);
        }
        for (;;) {
            TickType_t wait;
            {
                Lock lock(mutex_);
                if (reply_.size) {
                    waiter_ = nullptr;
                    if (reply_.size > sizeof reply.data) return false;
                    reply.size = reply_.size;
                    std::memcpy(reply.data, reply_.data, reply.size);
                    return true;
                }
                // The timeout applies to a stalled wire request, even in the middle of a batch.
                const auto elapsed = xTaskGetTickCount() - queuedAt_;
                if (!online_ || elapsed >= pdMS_TO_TICKS(4500)) {
                    waiter_ = nullptr;
                    pending_ = false;
                    remaining_ = 0;
                    next_ = nullptr;
                    readBatch_ = nullptr;
                    return false;
                }
                wait = pdMS_TO_TICKS(4500) - elapsed;
            }
            ulTaskNotifyTake(pdTRUE, wait);
        }
    }
    void exchange(const uint8_t *data, unsigned size, Frame &outgoing, LongFrame &longReply) {
        Lock lock(mutex_);
        if (size > Payload &&
            (!pending_ || request_.size != 3 + files::ReadRequestBytes ||
             request_.data[2] != uint8_t(files::Operation::Read) || data[0] != id_ ||
             data[1] != uint8_t(files::Status::Ok) || size > files::MaxReadBytes + 2 ||
             size > 2u + (unsigned(request_.data[7]) | unsigned(request_.data[8]) << 8))) {
            // Retries may arrive after the HTTP worker has already accepted this ID.
            outgoing.size = 2;
            outgoing.data[1] = 0;
            return;
        }
        const bool writing = pending_ && request_.data[2] == uint8_t(files::Operation::Write);
        const unsigned grant = writing && size == 4
            ? unsigned(data[2]) | unsigned(data[3]) << 8 : 0;
        const unsigned chunk = files::writeChunk(grant);
        if (pending_ && size >= 2 && data[0] == id_) {
            // Advance only after the instrument acknowledges the current request ID.
            if (readBatch_) {
                auto &batch = *readBatch_;
                const unsigned count = size - 2;
                auto status = files::Status(data[1]);
                if (status == files::Status::Ok) {
                    if (!count || count > readLimit_) status = files::Status::Io;
                    else {
                        std::memcpy(batch.buffer + batch.bytes, data + 2, count);
                        batch.bytes += count;
                    }
                }
                // Legacy sequential reads can cross a batch boundary. Return the
                // current batch before issuing a read that might overflow it.
                if (status == files::Status::Ok && batch.bytes < batch.capacity &&
                    (batch.extended || batch.capacity - batch.bytes >= files::ShortReadBytes)) queueRead();
                else {
                    reply_.size = 2;
                    reply_.data[1] = uint8_t(status);
                    readBatch_ = nullptr;
                    pending_ = false;
                    xTaskNotifyGive(waiter_);
                }
            } else if (remaining_ && data[1] == uint8_t(files::Status::Ok)) {
                const unsigned take = std::min(remaining_, chunk);
                queue(files::Operation::Write, next_, take);
                next_ += take;
                remaining_ -= take;
            } else {
                reply_.size = size;
                std::memcpy(reply_.data, data, size);
                xTaskNotifyGive(waiter_);
                pending_ = false;
                remaining_ = 0;
                next_ = nullptr;
            }
        }
        if (pending_ && request_.size > Payload && request_.size <= chunk + 3) {
            longReply = request_;
            longReply.sequence = outgoing.sequence;
            longReply.command = outgoing.command;
            longReply.data[0] = outgoing.data[0];
        } else if (pending_ && request_.size <= Payload) {
            outgoing.size = uint8_t(request_.size);
            std::memcpy(outgoing.data + 1, request_.data + 1, request_.size - 1);
        } else {
            outgoing.size = 2;
            outgoing.data[1] = 0;
        }
    }
private:
    void queueRead() {
        const auto &batch = *readBatch_;
        readLimit_ = std::min(batch.capacity - batch.bytes,
                             batch.extended ? files::MaxReadBytes : files::ShortReadBytes);
        uint8_t request[files::ReadRequestBytes];
        put32(request, batch.offset + batch.bytes);
        request[4] = uint8_t(readLimit_);
        request[5] = uint8_t(readLimit_ >> 8);
        queue(files::Operation::Read, request, batch.extended ? sizeof request : 0);
    }
    void queue(files::Operation op, const uint8_t *data, unsigned size) {
        if (++id_ == 0) ++id_;
        request_.size = size + 3;
        request_.data[1] = id_;
        request_.data[2] = uint8_t(op);
        if (size) std::memcpy(request_.data + 3, data, size);
        queuedAt_ = xTaskGetTickCount();
        pending_ = true;
    }
    class Lock {
    public:
        explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
        ~Lock() { xSemaphoreGive(mutex_); }
    private:
        SemaphoreHandle_t mutex_;
    };
    StaticSemaphore_t storage_{};
    SemaphoreHandle_t mutex_;
    std::atomic<bool> online_{false}, active_{false};
    std::atomic<unsigned> linkSession_{0};
    unsigned nextLinkSession_ = 0;
    LongFrame request_{};
    LongFrame reply_{};
    ReadBatch *readBatch_ = nullptr;
    unsigned readLimit_ = 0;
    const uint8_t *next_ = nullptr;
    unsigned remaining_ = 0;
    TaskHandle_t waiter_ = nullptr;
    TickType_t queuedAt_ = 0;
    uint8_t id_ = 0;
    bool pending_ = false;
};
}
