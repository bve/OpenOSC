#include "openosc/application/awg_files.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/storage/directories.hpp"
#include "openosc/storage/layout.hpp"
#include <cstdio>
#include <cstring>
#include <strings.h>

namespace openosc {
using Layout = storage::Layout;
bool AwgFiles::supportedName(const char *name) {
    const size_t length = std::strlen(name);
    return length > 4 && length < NameBytes && !strcasecmp(name + length - 4, ".CSV");
}
uint32_t AwgFiles::suggestedRate(const char *name) {
    const size_t length = std::strlen(name);
    if (length < 9 || strcasecmp(name + length - 4, ".CSV")) return 0;
    const char *end = name + length - 4;
    if (end - name < 4 || strncasecmp(end - 3, "Sps", 3)) return 0;
    end -= 3;
    double multiplier = 1;
    if (end > name && (end[-1] == 'k' || end[-1] == 'K')) { multiplier = 1e3; --end; }
    else if (end > name && (end[-1] == 'M' || end[-1] == 'm')) { multiplier = 1e6; --end; }
    const char *start = end;
    while (start > name && ((start[-1] >= '0' && start[-1] <= '9') || start[-1] == '.')) --start;
    if (start == end) return 0;
    double value = 0, scale = 0;
    bool point = false;
    for (const char *c = start; c < end; ++c) {
        if (*c == '.') { if (point) return 0; point = true; scale = 1; continue; }
        value = value * 10 + (*c - '0');
        if (point) scale *= 10;
    }
    if (scale) value /= scale;
    value *= multiplier;
    if (value < 1 || value > 100e6) return 0;
    return uint32_t(value + .5);
}
bool AwgFiles::atRoot() const { return !std::strcmp(path_, Layout::Awg); }
// Up one folder (".."), or into the selected one.
bool AwgFiles::enter() {
    error_ = nullptr;
    if (!directorySelected()) return true;
    const char *name = names_[selected_ - first_];
    if (!std::strcmp(name, "../")) {
        char *slash = std::strrchr(path_, '/');
        if (slash && slash > path_ + std::strlen(Layout::Awg) - 1) *slash = 0;
        if (std::strlen(path_) < std::strlen(Layout::Awg)) std::snprintf(path_, sizeof path_, "%s", Layout::Awg);
    } else {
        const size_t length = std::strlen(name) - 1; // Without the trailing "/".
        if (std::strlen(path_) + 1 + length >= sizeof path_) return fail(tr(TextId::MsgCannotReadOpenoscAwg));
        std::snprintf(path_ + std::strlen(path_), sizeof path_ - std::strlen(path_), "/%.*s", int(length), name);
    }
    selected_ = first_ = 0;
    restartPreview();
    return refresh();
}
bool AwgFiles::scan(unsigned first) {
    count_ = visible_ = 0; first_ = first;
    if (!fs_.mounted()) return fail(tr(TextId::MsgStorageNotAvailable));
    DIR directory{};
    FRESULT result = f_opendir(&directory, path_);
    if (result == FR_NO_PATH && atRoot()) { // The first time: the directory a computer copies the files into.
        if (storage::ensureDirectory(Layout::Awg) != FR_OK) return fail(tr(TextId::MsgCannotCreateOpenoscAwg));
        return true;
    }
    if (result == FR_NO_PATH) { std::snprintf(path_, sizeof path_, "%s", Layout::Awg); return scan(0); } // A folder gone: the top.
    if (result != FR_OK) return fail(tr(TextId::MsgCannotReadOpenoscAwg));
    if (!atRoot()) { // ".." first.
        if (first == 0 && visible_ < PageSize) { std::snprintf(names_[visible_], NameBytes, "../"); sizes_[visible_] = 0; directory_[visible_++] = true; }
        ++count_;
    }
    FILINFO info{};
    while ((result = f_readdir(&directory, &info)) == FR_OK && info.fname[0]) {
        const bool folder = info.fattrib & AM_DIR;
        if ((info.fattrib & (AM_HID | AM_SYS)) || (folder ? std::strlen(info.fname) + 2 > NameBytes : !supportedName(info.fname))) continue;
        if (count_ >= first && visible_ < PageSize) {
            const size_t length = std::strlen(info.fname);
            std::memcpy(names_[visible_], info.fname, length + 1); // Shorter than NameBytes, with room for a "/".
            if (folder) { names_[visible_][length] = '/'; names_[visible_][length + 1] = 0; }
            directory_[visible_] = folder;
            sizes_[visible_++] = folder ? 0 : uint32_t(info.fsize);
        }
        ++count_;
    }
    const FRESULT closed = f_closedir(&directory);
    return result == FR_OK && closed == FR_OK ? true : fail(tr(TextId::MsgCannotReadOpenoscAwg));
}
bool AwgFiles::refresh() {
    error_ = nullptr;
    restartPreview();
    if (!scan(selected_ / PageSize * PageSize)) return false;
    if (!count_) { selected_ = first_ = 0; return true; }
    if (selected_ >= count_) { selected_ = count_ - 1; return scan(selected_ / PageSize * PageSize); }
    return true;
}
bool AwgFiles::move(int direction) {
    if (!count_ || !direction || reading()) return false;
    restartPreview();
    selected_ = direction > 0 ? (selected_ + 1) % count_ : (selected_ + count_ - 1) % count_;
    return selected_ / PageSize * PageSize == first_ || refresh();
}
ui::ImageList AwgFiles::list() const {
    ui::ImageList page;
    page.visible = visible_; page.selected = selected_; page.first = first_; page.total = count_;
    page.empty = tr(TextId::MsgNoCsvFiles); page.location = path_;
    page.thumbnail.shown = count_ && !directorySelected();
    if (previewReady()) {
        page.thumbnail.low = low_; page.thumbnail.high = high_; page.thumbnail.columns = Columns;
        i18n::format<TextId::TotalPoints>(note_, sizeof note_, i18n::Integer(long(previewPoints_)));
        page.thumbnail.note = note_;
    } else if (previewFailed()) page.thumbnail.note = "-";
    else page.thumbnail.note = "...";
    for (unsigned i = 0; i < visible_; ++i) {
        page.names[i] = names_[i];
        const uint32_t bytes = sizes_[i];
        if (directory_[i]) values_[i][0] = 0;
        else if (bytes < 1024) std::snprintf(values_[i], sizeof values_[i], "%lu B", (unsigned long)bytes);
        else std::snprintf(values_[i], sizeof values_[i], "%lu KiB", (unsigned long)((bytes + 1023) / 1024));
        page.values[i] = values_[i];
    }
    return page;
}
// The codes of the file, collected for the thumbnail.
class AwgFiles::Thumb final : public generator::CodeSink {
public:
    Thumb(uint16_t *codes) : codes_(codes) {}
    bool put(unsigned index, uint16_t code) override {
        if (index < generator::ArbitraryLimits::MaximumPoints) codes_[index] = code;
        return true;
    }
private:
    uint16_t *codes_;
};
void AwgFiles::restartPreview() {
    if (previewing_) close();
    preview_ = Preview::None;
    moved_ = true;
}
void AwgFiles::finishPreview() {
    const unsigned n = previewPoints_ = csv_.points();
    for (unsigned c = 0; c < Columns; ++c) {
        unsigned from = unsigned(uint64_t(c) * n / Columns), to = unsigned(uint64_t(c + 1) * n / Columns);
        if (to <= from) to = from + 1;
        if (to > n) { to = n; from = n ? n - 1 : 0; }
        uint16_t low = 4095, high = 0;
        for (unsigned i = from; i < to; ++i) { low = codes_[i] < low ? codes_[i] : low; high = codes_[i] > high ? codes_[i] : high; }
        low_[c] = uint8_t(low >> 4); high_[c] = uint8_t(high >> 4);
    }
    preview_ = Preview::Ready;
}
bool AwgFiles::service(uint32_t now) {
    if (reading()) return false; // A load has the file.
    if (moved_) { moved_ = false; previewAt_ = now + 150; preview_ = count_ && !directorySelected() ? Preview::Waiting : Preview::None; return true; }
    if (preview_ == Preview::Waiting && int32_t(now - previewAt_) >= 0) {
        close();
        char path[PathBytes + NameBytes];
        std::snprintf(path, sizeof path, "%s/%s", path_, name());
        if (!name()[0] || sizes_[selected_ - first_] > generator::ArbitraryCsv::MaximumBytes || !fs_.mounted() || f_open(&file_, path, FA_READ) != FR_OK) {
            preview_ = Preview::Failed;
            return true;
        }
        open_ = previewing_ = true;
        csv_.begin();
        preview_ = Preview::Loading;
        return false;
    }
    if (preview_ == Preview::Loading && previewing_) {
        Thumb sink(codes_);
        const auto step = read(sink, SliceBytes);
        if (step == Step::More) return false;
        previewing_ = false;
        error_ = nullptr;
        if (step == Step::Done) finishPreview(); else preview_ = Preview::Failed;
        return true;
    }
    return false;
}
bool AwgFiles::selectedPath(char *path, size_t capacity) const {
    if (!name()[0] || directorySelected()) return false;
    return std::snprintf(path, capacity, "%s/%s", path_, name()) < int(capacity);
}
bool AwgFiles::openPath(const char *path) {
    close();
    error_ = nullptr;
    preview_ = Preview::None;
    FILINFO info{};
    if (!fs_.mounted() || f_stat(path, &info) != FR_OK || info.fsize > generator::ArbitraryCsv::MaximumBytes) return fail(tr(TextId::MsgCannotOpenFile));
    if (f_open(&file_, path, FA_READ) != FR_OK) return fail(tr(TextId::MsgCannotOpenFile));
    open_ = true;
    csv_.begin();
    return true;
}
bool AwgFiles::open() {
    close();
    if (preview_ == Preview::Loading) preview_ = Preview::None;
    error_ = nullptr;
    if (!name()[0] || directorySelected()) return fail(tr(TextId::MsgNoFileSelected));
    if (sizes_[selected_ - first_] > generator::ArbitraryCsv::MaximumBytes) return fail(tr(TextId::MsgFileLargerThan64Kib));
    char path[PathBytes + NameBytes];
    std::snprintf(path, sizeof path, "%s/%s", path_, name());
    if (!fs_.mounted() || f_open(&file_, path, FA_READ) != FR_OK) return fail(tr(TextId::MsgCannotOpenFile));
    open_ = true;
    csv_.begin();
    return true;
}
AwgFiles::Step AwgFiles::read(generator::CodeSink &sink, uint32_t budget) {
    if (!open_) { fail(tr(TextId::MsgNoFileOpen)); return Step::Failed; }
    bool ok = true, end = false;
    while (ok && !end && budget) {
        UINT count = 0;
        const UINT want = UINT(budget < sizeof chunk_ ? budget : sizeof chunk_);
        if (f_read(&file_, chunk_, want, &count) != FR_OK) { close(); fail(tr(TextId::MsgFileReadFailed)); return Step::Failed; }
        budget -= count;
        end = count < want;
        ok = csv_.feed(chunk_, count, sink);
    }
    if (ok && end) ok = csv_.finish(sink);
    if (!ok) {
        const auto e = csv_.error();
        if (e == generator::ArbitraryCsv::Error::TooFew || e == generator::ArbitraryCsv::Error::Size || e == generator::ArbitraryCsv::Error::Stage)
            i18n::format<TextId::AwgNotLoaded>(message_, sizeof message_, tr(generator::ArbitraryCsv::text(e)));
        else i18n::format<TextId::AwgLineError>(message_, sizeof message_, i18n::Integer(long(csv_.line())), tr(generator::ArbitraryCsv::text(e)));
        close();
        error_ = message_;
        return Step::Failed;
    }
    if (!end) return Step::More;
    close();
    return Step::Done;
}
void AwgFiles::close() {
    if (open_) f_close(&file_);
    open_ = previewing_ = false;
}
} // namespace openosc
