#pragma once
#include "file_mailbox.hpp"
#include "openosc/companion/module_update.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>

namespace openosc::companion {
// The module's update from module_update::File on the instrument or from its online link: checked against
// the running version, then staged at the end of the application's slot for Recovery to install. The
// online update also loads the instrument's firmware into /openosc/UPDATE.
class ModuleUpdate {
public:
    using State = module_update::State;
    explicit ModuleUpdate(FileMailbox &files) : files_(files) {}
    // The UART loop's ModuleUpdate request: false refuses it.
    bool handle(const Frame &request, Frame &reply, uint32_t now);
    // The same requests from the web page; false when another is under way or nothing was found.
    bool request(module_update::Request request, bool device = false);
    // The UART loop's OwnLink request (module_update.hpp): false refuses it.
    bool ownLink(const Frame &request, Frame &reply);
    State state() const { return state_.load(); }
    uint8_t percent() const { return percent_.load(); }
    const char *version() const { return header_.version; } // Zero padded to VersionBytes.
    bool online() const { return online_; }
    bool onlineFailed() const { return onlineFailed_; } // The last online check failed (the file checks go on).
    uint16_t model() const { return model_.load(); }
    const char *device() const { return device_; } // The device's firmware version, as its query gave it ("": not yet).
private:
    enum class Job : uint8_t { CheckFile, CheckOnline, Install, Fetch };
    static void task(void *self);
    void check();
    void checkOnline();
    void install();
    void fetch();
    bool start(State state, Job job);
    FileMailbox &files_;
    std::atomic<State> state_{State::Unknown};
    std::atomic<uint8_t> percent_{0};
    std::atomic<uint16_t> model_{0};
    std::atomic<bool> busy_{false};
    Job job_ = Job::CheckFile;
    module_update::Header header_{};
    bool online_ = false; // header_ came from the online link.
    bool onlineFailed_ = false;
    bool recheck_ = false; // The channel changed during a job: its check once that job is done.
    uint8_t rechecks_ = 0;
    uint32_t checkedAt_ = 0;
    bool checked_ = false;
    char device_[module_update::VersionBytes + 1]{};
    char staged_[module_update::LinkBytes + 1]{}; // An own link the device writes, until its last piece.
    uint8_t stagedLength_ = 0;
};
}
