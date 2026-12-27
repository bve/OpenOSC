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
    bool call(files::Operation op, const uint8_t *data, unsigned size, Frame &reply) {
        if (!online_ || (op != files::Operation::Write && size > files::Chunk)) return false;
        {
            Lock lock(mutex_);
            if (!online_) return false;
            waiter_ = xTaskGetCurrentTaskHandle();
            const unsigned take = std::min(size, files::Chunk);
            remaining_ = size - take;
            next_ = remaining_ ? data + take : nullptr;
            reply_.size = 0;
            queue(op, data, take);
        }
        for (;;) {
            TickType_t wait;
            {
                Lock lock(mutex_);
                if (reply_.size) {
                    waiter_ = nullptr;
                    reply = reply_;
                    return true;
                }
                // The timeout applies to a stalled wire request, even in the middle of a batch.
                const auto elapsed = xTaskGetTickCount() - queuedAt_;
                if (!online_ || elapsed >= pdMS_TO_TICKS(4500)) {
                    waiter_ = nullptr;
                    pending_ = false;
                    remaining_ = 0;
                    next_ = nullptr;
                    return false;
                }
                wait = pdMS_TO_TICKS(4500) - elapsed;
            }
            ulTaskNotifyTake(pdTRUE, wait);
        }
    }
    void exchange(const Frame &incoming, Frame &outgoing, LongFrame &longReply) {
        Lock lock(mutex_);
        const bool writing = pending_ && request_.data[2] == uint8_t(files::Operation::Write);
        const unsigned grant = writing && incoming.size == 4
            ? unsigned(incoming.data[2]) | unsigned(incoming.data[3]) << 8 : 0;
        const unsigned chunk = files::writeChunk(grant);
        if (pending_ && incoming.size >= 2 && incoming.data[0] == id_) {
            // Advance only after the instrument acknowledges the current request ID.
            if (remaining_ && incoming.data[1] == uint8_t(files::Status::Ok)) {
                const unsigned take = std::min(remaining_, chunk);
                queue(files::Operation::Write, next_, take);
                next_ += take;
                remaining_ -= take;
            } else {
                reply_ = incoming;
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
    Frame reply_{};
    const uint8_t *next_ = nullptr;
    unsigned remaining_ = 0;
    TaskHandle_t waiter_ = nullptr;
    TickType_t queuedAt_ = 0;
    uint8_t id_ = 0;
    bool pending_ = false;
};
}
