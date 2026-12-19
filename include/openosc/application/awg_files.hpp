#pragma once
#include "openosc/generator/arbitrary.hpp"
#include "openosc/storage/filesystem.hpp"
#include "openosc/ui/images/browser.hpp"

namespace openosc {
// GEN > Waveform > AWG file (both boards, GitHub #175, docs/AWG.md): the waveform files in /openosc/AWG
// (*.CSV, a page of names at a time, as the screenshots' list) and the chosen one read in slices
// (SliceBytes a main-loop pass) through ArbitraryCsv into the generator's stage. No file is held while
// the list shows. The controller owns one only while the list is open (from the LVGL heap: no DTCM,
// no acquisition memory) and gives the codes their stage (generator::Output::beginArbitrary).
class AwgFiles {
public:
    static constexpr unsigned PageSize = ui::ImageList::Rows, NameBytes = 64;
    static constexpr uint32_t SliceBytes = 2048; // A pass's share: well under a millisecond of NOR reading.
    explicit AwgFiles(Filesystem &fs) : fs_(fs) {}
    ~AwgFiles() { close(); }
    AwgFiles(const AwgFiles &) = delete;
    AwgFiles &operator=(const AwgFiles &) = delete;
    static bool supportedName(const char *name);
    // The sample rate a file name suggests: "Sweep_8192Sps.csv" or "Sweep_8.192kSps.csv" (k, M; any case) is
    // 8192 S/s. 0: the name has no such suffix (the file behaves as any other).
    static uint32_t suggestedRate(const char *name);
    static constexpr unsigned PathBytes = 96;
    // Folders inside /openosc/AWG are listed too (a trailing "/"; ".." goes up). A selected folder is
    // entered, not loaded.
    bool directorySelected() const { return count_ && selected_ - first_ < visible_ && directory_[selected_ - first_]; }
    bool enter();              // Into the selected folder (or up for ".."). False: error().
    bool refresh();            // The page with the selection (the directory made when missing). False: error().
    bool move(int direction);  // Wraps, as the screenshots' list.
    ui::ImageList list() const;                    // With the thumbnail (note: nullptr until it is there).
    const char *name() const { return count_ && selected_ - first_ < visible_ ? names_[selected_ - first_] : ""; }
    unsigned count() const { return count_; }
    // The selected file opened for reading (false: error()); then read() a slice at a time into `sink`
    // until it is done (true) or failed (false, error()); points() the codes it held.
    bool open();
    bool openPath(const char *path);   // A file by its whole path (the waveform of the last session).
    bool selectedPath(char *path, size_t capacity) const; // The selected file's whole path.
    enum class Step : uint8_t { More, Done, Failed };
    Step read(generator::CodeSink &sink, uint32_t budget = SliceBytes);
    void close();
    bool reading() const { return open_ && !previewing_; }
    // The selected file's thumbnail: read a slice a pass once the selection has rested (service()), for
    // the list's picture. True from service() when the list should be drawn again.
    bool service(uint32_t now);
    bool previewReady() const { return preview_ == Preview::Ready; }
    unsigned previewPoints() const { return previewPoints_; }
    const uint8_t *thumbLow() const { return low_; }
    const uint8_t *thumbHigh() const { return high_; }
    bool previewFailed() const { return preview_ == Preview::Failed; }
    bool previewLoading() const { return preview_ == Preview::Loading || preview_ == Preview::Waiting; }
    unsigned points() const { return csv_.points(); }
    const char *error() const { return error_; }
private:
    enum class Preview : uint8_t { None, Waiting, Loading, Ready, Failed };
    class Thumb;
    void restartPreview();
    void finishPreview();
    bool fail(const char *message) { error_ = message; return false; }
    bool atRoot() const;
    bool scan(unsigned first);
    Filesystem &fs_;
    char names_[PageSize][NameBytes]{};
    uint32_t sizes_[PageSize]{};
    bool directory_[PageSize]{};
    char path_[PathBytes] = "/openosc/AWG"; // The folder the list shows.
    mutable char values_[PageSize][16]{};
    unsigned count_ = 0, selected_ = 0, first_ = 0, visible_ = 0;
    FIL file_{};
    bool open_ = false;
    generator::ArbitraryCsv csv_;
    char chunk_[512];
    static constexpr unsigned Columns = ui::ImageList::Thumbnail::Columns;
    uint16_t codes_[generator::ArbitraryLimits::MaximumPoints]{}; // The file's codes, for the thumbnail.
    uint8_t low_[Columns]{}, high_[Columns]{};
    Preview preview_ = Preview::None;
    bool previewing_ = false, moved_ = false;
    unsigned previewPoints_ = 0;
    uint32_t previewAt_ = 0;
    mutable char note_[32]{};
    char message_[128]{}; // "Line 12: code above 4095".
    const char *error_ = nullptr;
};
} // namespace openosc
