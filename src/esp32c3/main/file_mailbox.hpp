#pragma once
#include "openosc/companion/file_wire.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <atomic>

namespace openosc::companion {
// The HTTP server is the sole requester. The UART loop only exchanges queued frames.
class FileMailbox {
public:
    FileMailbox() : mutex_(xSemaphoreCreateMutexStatic(&storage_)),
                    answered_(xSemaphoreCreateBinaryStatic(&answerStorage_)) {}
    bool active() const { return active_.load(); }
    void active(bool value) { active_ = value; }
    void online(bool value) {
        Lock lock(mutex_);
        online_ = value;
        if (!online_ && pending_) {
            pending_ = false;
            xSemaphoreGive(answered_);
        }
    }
    bool call(files::Operation op, const uint8_t *data, unsigned size, Frame &reply) {
        if (size > files::Chunk || (size && !data)) return false;
        {
            Lock lock(mutex_);
            if (!online_) return false;
            xSemaphoreTake(answered_, 0); // Discard a reply that raced the previous timeout.
            if (++id_ == 0) ++id_;
            request_ = {};
            request_.size = size + 3;
            request_.data[1] = id_;
            request_.data[2] = uint8_t(op);
            if (size) std::memcpy(request_.data + 3, data, size);
            reply_.size = 0;
            pending_ = true;
        }
        xSemaphoreTake(answered_, pdMS_TO_TICKS(4500));
        Lock lock(mutex_);
        pending_ = false;
        if (!online_ || !reply_.size) return false;
        reply = reply_;
        return true;
    }
    void exchange(const Frame &incoming, Frame &outgoing) {
        Lock lock(mutex_);
        if (pending_ && incoming.size >= 2 && incoming.data[0] == id_) {
            reply_ = incoming;
            pending_ = false;
            xSemaphoreGive(answered_);
        }
        if (pending_) {
            outgoing.size = request_.size;
            std::memcpy(outgoing.data + 1, request_.data + 1, request_.size - 1);
        } else {
            outgoing.size = 2;
            outgoing.data[1] = 0;
        }
    }
private:
    class Lock {
    public:
        explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
        ~Lock() { xSemaphoreGive(mutex_); }
    private:
        SemaphoreHandle_t mutex_;
    };
    StaticSemaphore_t storage_{}, answerStorage_{};
    SemaphoreHandle_t mutex_, answered_;
    bool pending_ = false, online_ = false; // Protected by mutex_.
    std::atomic<bool> active_{false};
    Frame request_{}, reply_{};
    uint8_t id_ = 0;
};
}
