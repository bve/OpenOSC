#include "openosc/application/controller.hpp"
#if defined(__arm__)
#include "openosc/companion/file_storage.hpp"
#endif
#include "openosc/platform/board.hpp"
#include "openosc/platform/recovery_request.hpp"
#include "openosc/storage/layout.hpp"
#include <cstdio>

namespace openosc {
void ApplicationController::recoveryFromSettings(uint32_t) {
    if (recoveryPending_ || shutdownSequence_.active()) return; // Keep an accepted SCPI request through the handoff.
    recoveryInstall_[0] = 0;
    confirmShutdown(ShutdownAction::Recovery);
}
#if defined(__arm__)
// ZT703S/ZT706S: OpenOSC's Recovery installs the image from /openosc/UPDATE by name and starts it.
bool ApplicationController::offerUpdate() {
    static char notice[sizeof companion::uploadedName + 64];
    const char *name = companion::uploadedName;
    if (!*name || !RecoveryRequest::installSupported() || !fs_.mounted() || upload_.staged(name)) return false;
    const bool unasked = webLoadAt_ && !webOwnLink_ && Board::milliseconds() - webLoadAt_ < 10000 && panel_ != Panel::Confirmation;
    webLoadAt_ = 0; // Before the battery check: else a later offer would still count as asked on the web page.
    if (updateBatteryLow()) return true;
    std::snprintf(notice, sizeof notice, "%s. Recovery installs it and restarts. Do not switch off.", name);
    std::snprintf(recoveryInstall_, sizeof recoveryInstall_, "%s", name);
    confirmAction_ = ShutdownAction::Recovery;
    if (unasked) { requestShutdown(Board::milliseconds()); return true; } // Asked on the module's web page.
    confirmOperation(ui::Confirmation("INSTALL UPDATE?", "Install", notice), &ApplicationController::requestShutdown);
    return true;
}
#endif
#if defined(__arm__)
// On its battery under 20 %, no update starts: one cut short leaves the device to its bootloader.
bool ApplicationController::updateBatteryLow() {
    const auto &battery = battery_.state();
    if (!battery.valid || battery.external || battery.percent >= 20) return false;
    view_.notify(Tooltip::Critical, "Battery under 20 %: connect power to install the update.", Board::milliseconds());
    return true;
}
#endif
void ApplicationController::serviceRecovery(uint32_t now) {
#if defined(__arm__)
    if (companion::uploadedUpdate && !recoveryPending_ && !shutdownSequence_.active()) { companion::uploadedUpdate = false; offerUpdate(); }
#endif
    if (!recoveryPending_ || int32_t(now-recoveryAt_)<0) return;
    recoveryPending_=false;
    confirmAction_=ShutdownAction::Recovery; requestShutdown(now);
}
} // namespace openosc
