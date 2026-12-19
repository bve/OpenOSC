#include "openosc/application/controller.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/platform/input.hpp"
#include "openosc/storage/directories.hpp"
#include "openosc/storage/layout.hpp"
#include "openosc/ui/scope/format.hpp"
#include <cstdio>
#include <cstring>
#include <new>
#include <type_traits>

// GEN > Waveform > AWG file (both boards, GitHub #175, docs/AWG.md): the /openosc/AWG list, and the chosen
// CSV read a slice a main-loop pass into the generator's stage (the waveform in force stays until the
// whole file is validated), then committed. Up/Down select, MENU (or Right, F1) loads, F4 back to
// WAVEFORM; MODE leaves as anywhere (the browser and an unfinished load go, serviceAwgFiles).
namespace openosc {
void ApplicationController::beginGeneratorEditor(ui::GeneratorEditor::Page page) {
    const auto &output = data_.generator();
    const auto snapshot = output.snapshot();
    generatorEditor_.begin(output.settings(), page, snapshot.timerHz);
    const bool file = snapshot.arbitrarySource == generator::ArbitrarySource::File && snapshot.arbitraryRevision == awgRevision_;
    generatorEditor_.arbitrary({snapshot.arbitrarySamples, snapshot.arbitraryPoints, snapshot.arbitraryRevision, file ? awgFile_ : ""});
}
void ApplicationController::openAwgFiles(uint32_t now) {
    if (awgRestore_ == 1) { // The list was asked for while the last waveform was being read: that stops.
        data_.generator().abortArbitrary(awgFiles_);
        closeAwgFiles(false);
        awgRestore_ = 2;
    }
    if (!awgFiles_) {
        void *memory = lv_malloc(sizeof(AwgFiles));
        if (!memory) { view_.notify(Tooltip::Critical, tr(TextId::MsgNotEnoughMemoryForTheFileList), now); return; }
        awgFiles_ = new (memory) AwgFiles(fs_);
    }
    panel_ = Panel::AwgFiles;
    if (!awgFiles_->refresh()) view_.notify(Tooltip::Critical, awgFiles_->error(), now);
    showAwgFiles();
    refreshSoftKeys();
}
void ApplicationController::closeAwgFiles(bool toPanel) {
    if (awgFiles_) {
        data_.generator().abortArbitrary(awgFiles_); // An unfinished load: the waveform in force stays.
        awgFiles_->~AwgFiles();                       // Closes its file.
        lv_free(awgFiles_);
        awgFiles_ = nullptr;
    }
    if (!toPanel) return;
    using Editor = ui::GeneratorEditor;
    openGeneratorPage(Editor::Page::Wave, Editor::index(Editor::Page::Wave, Editor::Row::File));
}
void ApplicationController::showAwgFiles() {
    if (awgFiles_ && uiReady_) view_.awgFiles(awgFiles_->list());
}
void ApplicationController::awgFileKeys(uint32_t keys, uint32_t now) {
    if (!keys || !awgFiles_) return;
    if (keys & Keypad::F4) { closeAwgFiles(true); return; } // Also cancels a load in progress.
    if (awgFiles_->reading()) return;
    if (keys & (Keypad::Up | Keypad::Down)) {
        if (!awgFiles_->move(keys & Keypad::Down ? 1 : -1) && awgFiles_->error()) view_.notify(Tooltip::Critical, awgFiles_->error(), now);
        showAwgFiles();
        return;
    }
    if ((keys & (Keypad::Menu | Keypad::Right | Keypad::F1)) && awgFiles_->count()) {
        if (awgFiles_->directorySelected()) { // A folder: into it, or up.
            if (!awgFiles_->enter() && awgFiles_->error()) view_.notify(Tooltip::Critical, awgFiles_->error(), now);
            showAwgFiles();
        } else loadAwgFile(now);
        refreshSoftKeys();
    }
}
void ApplicationController::loadAwgFile(uint32_t now) {
    using Stage = generator::ArbitraryBanks::Stage;
    auto &output = data_.generator();
    if (data_.zeroBusy() || bodeOwns()) { view_.notify(Tooltip::Unavailable, tr(TextId::MsgGeneratorInUse), now); return; }
    switch (output.beginArbitrary(awgFiles_)) {
    case Stage::Ready: break;
    case Stage::Busy: view_.notify(Tooltip::Unavailable, tr(TextId::MsgAwgMemoryInUseOverUsb), now); return;
    case Stage::Conflict: view_.notify(Tooltip::Unavailable, tr(TextId::MsgTurnTheOutputOffOrSelectAwg), now); return;
    default: view_.notify(Tooltip::Unavailable, tr(TextId::MsgNoAwgOnThisGenerator), now); return;
    }
    if (!awgFiles_->open()) { output.abortArbitrary(awgFiles_); view_.notify(Tooltip::Critical, awgFiles_->error(), now); return; }
    char text[128];
    i18n::format<TextId::AwgLoading>(text, sizeof text, awgFiles_->name());
    view_.notify(Tooltip::Progress, text, now);
}
// The file loaded last is kept in the settings file (generator "awg_file"), its path inside /openosc/AWG.
void ApplicationController::rememberAwg(const char *path, uint32_t now) {
    const size_t root = std::strlen(storage::Layout::Awg) + 1; // "/openosc/AWG/"
    if (std::strlen(path) <= root || std::strlen(path) - root >= sizeof prefs_.generatorAwgFile) return;
    if (!std::strcmp(prefs_.generatorAwgFile, path + root)) return;
    std::snprintf(prefs_.generatorAwgFile, sizeof prefs_.generatorAwgFile, "%s", path + root);
    changed(now);
}
// At power-on: the file of the last load, through the same reader, without the list or a notice.
// Whatever goes wrong leaves the generator as it was (a waveform is chosen again from the list).
void ApplicationController::restoreAwg(uint32_t now) {
    if (awgRestore_ == 2 || panel_ == Panel::AwgFiles) return;
    if (awgRestore_ == 0) {
        if (!fs_.mounted()) { if (now > 20000) awgRestore_ = 2; return; }
        if (!uiReady_ || data_.zeroBusy() || bodeOwns() || awgFiles_) return;
        char path[AwgFiles::PathBytes + AwgFiles::NameBytes]{};
        std::snprintf(path, sizeof path, "%s/%s", storage::Layout::Awg, prefs_.generatorAwgFile);
        if (!prefs_.generatorAwgFile[0]) path[0] = 0;
        if (!path[0] || data_.generator().arbitrarySamples()) { awgRestore_ = 2; return; }
        void *memory = lv_malloc(sizeof(AwgFiles));
        if (!memory) { awgRestore_ = 2; return; }
        awgFiles_ = new (memory) AwgFiles(fs_);
        if (data_.generator().beginArbitrary(awgFiles_) != generator::ArbitraryBanks::Stage::Ready || !awgFiles_->openPath(path)) {
            data_.generator().abortArbitrary(awgFiles_);
            closeAwgFiles(false);
            awgRestore_ = 2;
            return;
        }
        awgRestore_ = 1;
        return;
    }
    if (!awgFiles_) { awgRestore_ = 2; return; }
    auto &output = data_.generator();
    generator::OutputStage<std::remove_reference_t<decltype(output)>> stage(output, awgFiles_);
    const auto step = awgFiles_->read(stage);
    if (step == AwgFiles::Step::More) return;
    if (step == AwgFiles::Step::Failed || data_.zeroBusy() || bodeOwns() || !commitArbitrary(awgFiles_, awgFiles_->points(), generator::ArbitrarySource::File, now))
        output.abortArbitrary(awgFiles_);
    closeAwgFiles(false);
    awgRestore_ = 2;
}
void ApplicationController::serviceAwgFiles(uint32_t now) {
    if (awgRestore_ != 2) { restoreAwg(now); if (awgRestore_ == 1) return; }
    if (!awgFiles_) return;
    if (panel_ != Panel::AwgFiles) { closeAwgFiles(false); return; } // MODE, Remote, a shutdown, any other path.
    if (awgFiles_->service(now)) { showAwgFiles(); refreshSoftKeys(); }
    if (!awgFiles_->reading()) return;
    auto &output = data_.generator();
    generator::OutputStage<std::remove_reference_t<decltype(output)>> stage(output, awgFiles_);
    const auto step = awgFiles_->read(stage);
    if (step == AwgFiles::Step::More) return;
    char text[96];
    if (step == AwgFiles::Step::Failed) {
        output.abortArbitrary(awgFiles_);
        view_.notify(Tooltip::Critical, awgFiles_->error(), now);
        refreshSoftKeys();
        return;
    }
    const unsigned points = awgFiles_->points();
    if (data_.zeroBusy() || bodeOwns() || !commitArbitrary(awgFiles_, points, generator::ArbitrarySource::File, now)) {
        output.abortArbitrary(awgFiles_);
        view_.notify(Tooltip::Critical, tr(TextId::MsgNotLoadedWaveformMemoryOrRateUnavailable), now);
        refreshSoftKeys();
        return;
    }
    std::snprintf(awgFile_, sizeof awgFile_, "%s", awgFiles_->name());
    {
        char path[AwgFiles::PathBytes + AwgFiles::NameBytes];
        if (awgFiles_->selectedPath(path, sizeof path)) rememberAwg(path, now);
    }
    awgRevision_ = output.snapshot().arbitraryRevision;
    i18n::format<TextId::AwgLoaded>(text, sizeof text, awgFile_, i18n::Integer(long(points)));
    view_.notify(Tooltip::Done, text, now);
    awgSuggestedRate_ = AwgFiles::suggestedRate(awgFile_);
    if (!output.settings().arbitrary() && !output.enabled()) { // Output off: selected before the menu is rebuilt, so it shows at once.
        auto settings = output.settings();
        settings.shape = generator::Shape::Arbitrary;
        applyGenerator(settings, now);
    }
    closeAwgFiles(true);
    awgFollowUp(now);
}
void ApplicationController::awgFollowUp(uint32_t now) {
    auto settings = data_.generator().settings();
    if (!settings.arbitrary()) {
        if (data_.generator().enabled()) { // Another waveform plays: asked.
            std::snprintf(awgAskTitle_, sizeof awgAskTitle_, "%s", tr(TextId::AwgSelectTitle));
            std::snprintf(awgAskAction_, sizeof awgAskAction_, "%s", tr(TextId::AwgSelectAction));
            std::snprintf(awgAskNotice_, sizeof awgAskNotice_, "%s", tr(TextId::AwgSelectNotice));
            confirmOperation(ui::Confirmation(awgAskTitle_, awgAskAction_, awgAskNotice_), &ApplicationController::awgSelectArbitrary);
            return;
        }
        settings.shape = generator::Shape::Arbitrary; // The output is off: selected, and left off.
        if (!applyGenerator(settings, now)) { awgSuggestedRate_ = 0; return; }
    }
    if (awgSuggestedRate_ && awgSuggestedRate_ != settings.arbitrarySamplesPerSecond) {
        char rate[24], current[24];
        plot::Format::quantity(double(awgSuggestedRate_), "S/s", rate, sizeof rate);
        plot::Format::quantity(double(settings.arbitrarySamplesPerSecond), "S/s", current, sizeof current);
        std::snprintf(awgAskTitle_, sizeof awgAskTitle_, "%s", tr(TextId::AwgRateTitle));
        i18n::format<TextId::AwgRateAction>(awgAskAction_, sizeof awgAskAction_, rate);
        i18n::format<TextId::AwgRateNotice>(awgAskNotice_, sizeof awgAskNotice_, rate, current);
        confirmOperation(ui::Confirmation(awgAskTitle_, awgAskAction_, awgAskNotice_), &ApplicationController::awgUseRate);
        return;
    }
    awgSuggestedRate_ = 0;
}
void ApplicationController::awgSelectArbitrary(uint32_t now) {
    auto settings = data_.generator().settings();
    settings.shape = generator::Shape::Arbitrary;
    if (!applyGenerator(settings, now)) { view_.notify(Tooltip::Unavailable, tr(TextId::MsgUnsupportedOutputSettings), now); awgSuggestedRate_ = 0; }
    leaveConfirmation(now);
    if (awgSuggestedRate_) awgFollowUp(now);
}
void ApplicationController::awgUseRate(uint32_t now) {
    auto settings = data_.generator().settings();
    settings.arbitrarySamplesPerSecond = awgSuggestedRate_;
    awgSuggestedRate_ = 0;
    if (!applyGenerator(settings, now)) view_.notify(Tooltip::Unavailable, tr(TextId::MsgUnsupportedSampleRate), now);
    leaveConfirmation(now);
}
ui::SoftKeys ApplicationController::awgSoftKeys() const {
    ui::SoftKeys keys;
    keys.keys[3] = {TextId::Back, TextId::MsgWaveform, true};
    if (awgFiles_ && awgFiles_->count() && !awgFiles_->reading()) keys.keys[0] = {awgFiles_->directorySelected() ? TextId::MsgOpen : TextId::MsgLoad, "MENU", true};
    return keys;
}
} // namespace openosc
