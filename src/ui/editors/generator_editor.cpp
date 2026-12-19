#include "openosc/ui/editors/generator_editor.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/generator/frequency.hpp"
#include "openosc/ui/scope/format.hpp"
#include <algorithm>
#include <cstdio>

namespace openosc::ui {
namespace {
using Caps = generator::Capabilities;
using Row = GeneratorEditor::Row;
constexpr Row DacWaveRows[] = {Row::Shape, Row::Duty, Row::Level, Row::Frequency, Row::File};
constexpr Row ModuleWaveRows[] = {Row::Shape, Row::Duty, Row::Amplitude, Row::Frequency, Row::File};
constexpr const Row *WaveRows = Caps::Levels ? DacWaveRows : ModuleWaveRows;
constexpr unsigned WaveCount = Caps::Levels ? sizeof DacWaveRows / sizeof *DacWaveRows : sizeof ModuleWaveRows / sizeof *ModuleWaveRows;
// Layout last: the screen's block order (GENERATOR LAYOUT), not a setting of the output. The ZT703S's
// square path and DAC limits are a page of their own; the module has neither.
constexpr Row DacParameters[] = {Row::Level, Row::Duty, Row::Preset, Row::Frequency, Row::OutputSettings, Row::Layout};
constexpr Row ModuleParameters[] = {Row::Amplitude, Row::Duty, Row::Preset, Row::Frequency, Row::Layout};
constexpr Row OutputRows[] = {Row::Drive, Row::Span, Row::Centre, Row::MinimumCode, Row::MaximumCode, Row::SweepMode, Row::SweepStart, Row::SweepStop,
                              Row::SweepTime, Row::SweepDirection, Row::BurstCycles, Row::BurstIdle, Row::FullScale};
// The sweep and the burst are the DAC's, for the built-in shapes.
bool streams(const generator::Settings &s) { return !s.arbitrary(); }
// 1, 2, 5 steps up and down the decades: the sweep's ends.
uint32_t ladder(uint32_t hertz, int direction) {
    uint32_t decade = 1;
    while (decade * 10 <= hertz && decade < 100000000) decade *= 10;
    static constexpr uint32_t mantissas[] = {1, 2, 5, 10};
    if (direction > 0) {
        for (const uint32_t m : mantissas) if (m * decade > hertz) return m * decade;
        return hertz;
    }
    for (unsigned i = 4; i-- > 0;) if (mantissas[i] * decade < hertz) return mantissas[i] * decade;
    return decade >= 10 ? decade / 10 * 5 : 1;
}
template <size_t N> constexpr unsigned rowCount(const Row (&)[N]) { return N; }
constexpr auto Presets = GeneratorEditor::Presets;
constexpr unsigned PresetCount = GeneratorEditor::PresetCount;
// The reference has a place only where main OUTPUT had one: the ZT703S DAC/PWM jack.
constexpr unsigned PresetOptions = PresetCount + (Caps::Levels ? 1 : 0);
// Only a Dedicated square has a drive to choose; elsewhere the row tells the path in use.
bool drives(const generator::Settings &s) { return s.shape == generator::Shape::Square && s.level == generator::Level::Dedicated; }
}
// The waveform choice: each built-in shape drawn with the draft's level, duty and frequency.
bool GeneratorEditor::optionPreview(unsigned index, unsigned option, generator::Settings &output) const {
    if (row(index) != Row::Shape || option >= generator::ShapeCount || generator::Shape(option) == generator::Shape::Arbitrary) return false;
    output = draft_.settings;
    output.shape = generator::Shape(option);
    return true;
}
// Output settings in four groups: the level, the sweep, the burst, the calibration.
TextId GeneratorEditor::groupName(unsigned group) const {
    switch (group) {
    case 0: return TextId::Level;
    case 1: return TextId::GeneratorSweep;
    case 2: return TextId::GeneratorGroupBurst;
    default: return TextId::GeneratorGroupCalibrate;
    }
}
unsigned GeneratorEditor::groupOf(unsigned index) const {
    switch (row(index)) {
    case Row::SweepMode: case Row::SweepStart: case Row::SweepStop: case Row::SweepTime: case Row::SweepDirection: return 1;
    case Row::BurstCycles: case Row::BurstIdle: return 2;
    case Row::FullScale: return 3;
    default: return 0;
    }
}
unsigned GeneratorEditor::count() const {
    switch (page_) {
    case Page::Wave: return WaveCount;
    case Page::Output: return Caps::Levels ? rowCount(OutputRows) : 0;
    default: return Caps::Levels ? rowCount(DacParameters) : rowCount(ModuleParameters);
    }
}
GeneratorEditor::Row GeneratorEditor::row(unsigned index) const {
    const Row *rows = page_ == Page::Wave ? WaveRows : page_ == Page::Output ? OutputRows : Caps::Levels ? DacParameters : ModuleParameters;
    return index < count() ? rows[index] : Row::Frequency;
}
unsigned GeneratorEditor::index(Row r) const {
    for (unsigned i = 0; i < count(); ++i) if (row(i) == r) return i;
    return 0;
}
unsigned GeneratorEditor::index(Page page, Row r) {
    GeneratorEditor editor; // The rows depend on the page and the board only.
    editor.page_ = page;
    return editor.index(r);
}
PropertyKind GeneratorEditor::kind(unsigned index) const {
    switch (row(index)) {
    case Row::Level: return draft_.settings.arbitrary() && wave() ? PropertyKind::Info : PropertyKind::Choice; // AWG: the waveform's codes.
    case Row::Amplitude: return draft_.settings.arbitrary() && wave() ? PropertyKind::Info : PropertyKind::Number;
    case Row::Shape: case Row::Preset: return PropertyKind::Choice;
    case Row::File: case Row::Layout: case Row::OutputSettings: return PropertyKind::Page; // The AWG file list, GENERATOR LAYOUT, OUTPUT SETTINGS.
    case Row::Drive: return drives(draft_.settings) ? PropertyKind::Choice : PropertyKind::Info;
    case Row::Duty: return Caps::duty(draft_.settings.shape) ? PropertyKind::Number : PropertyKind::Info;
    case Row::MinimumCode: case Row::MaximumCode: case Row::Span: case Row::Centre: case Row::FullScale: return PropertyKind::Number;
    case Row::SweepMode: case Row::SweepDirection: return streams(draft_.settings) ? PropertyKind::Choice : PropertyKind::Info;
    case Row::SweepStart: case Row::SweepStop: case Row::SweepTime: case Row::BurstCycles: case Row::BurstIdle:
        return streams(draft_.settings) ? PropertyKind::Number : PropertyKind::Info;
    case Row::Frequency: return PropertyKind::Info; // Set in the frequency editor.
    }
    return PropertyKind::Info;
}
TextId GeneratorEditor::nameId(unsigned index) const {
    static constexpr TextId names[] = {TextId::Wave, TextId::Duty, TextId::Level, TextId::Amplitude, TextId::DacMinimum, TextId::DacMaximum,
                                       TextId::Preset, TextId::Frequency, TextId::SquareOut, TextId::AnalyzeLayout, TextId::AwgFile,
                                       TextId::GeneratorOutputSettings, TextId::Amplitude, TextId::SettingsOffset, TextId::GeneratorSweep, TextId::GeneratorSweepStart,
                                       TextId::GeneratorSweepStop, TextId::GeneratorSweepTime, TextId::GeneratorSweepDirection, TextId::GeneratorBurstCycles,
                                       TextId::GeneratorBurstIdle, TextId::GeneratorFullScale};
    const Row r = row(index);
    return r == Row::Frequency && wave() && draft_.settings.arbitrary() ? TextId::CounterSampleRate : names[unsigned(r)];
}
unsigned GeneratorEditor::options(unsigned index) const {
    switch (row(index)) {
    case Row::Shape: return generator::ShapeCount;
    case Row::Level: return 4;
    case Row::Preset: return PresetOptions;
    case Row::Drive: return drives(draft_.settings) ? 2 : 0;
    case Row::SweepMode: case Row::SweepDirection: return streams(draft_.settings) ? 3 : 0;
    default: return 0;
    }
}
unsigned GeneratorEditor::option(unsigned index) const {
    switch (row(index)) {
    case Row::Shape: return unsigned(draft_.settings.shape);
    case Row::Level: return unsigned(draft_.settings.level);
    case Row::Drive: return unsigned(draft_.settings.squareDrive);
    case Row::SweepMode: return unsigned(draft_.settings.sweep);
    case Row::SweepDirection: return unsigned(draft_.settings.sweepDirection);
    case Row::Preset: // A frequency off the presets is none of them until one is chosen.
        for (unsigned i = 0; i < PresetCount; ++i) if (draft_.settings.frequencyHz.value() == Presets[i]) return i;
        return PresetOptions;
    default: return 0;
    }
}
void GeneratorEditor::optionName(unsigned index, unsigned option, char *output, size_t capacity) const {
    switch (row(index)) {
    case Row::Shape: i18n::copy(output, capacity, generator::ShapeTexts[option % generator::ShapeCount]); break;
    case Row::Level: i18n::copy(output, capacity, generator::Levels::Texts[option % 4]); break;
    case Row::Drive: i18n::copy(output, capacity, option ? TextId::DrivePwmAlways : TextId::DriveFactory); break;
    case Row::SweepMode: i18n::copy(output, capacity, option == 0 ? TextId::Off : option == 1 ? TextId::ControlsLinear : TextId::GeneratorSweepLog); break;
    case Row::SweepDirection:
        i18n::copy(output, capacity, option == 0 ? TextId::GeneratorSweepUp : option == 1 ? TextId::GeneratorSweepDown : TextId::GeneratorSweepUpdown);
        break;
    case Row::Preset:
        if (option == Reference) i18n::copy(output, capacity, TextId::PresetReference);
        else plot::Format::quantity(Presets[option % PresetCount], "Hz", output, capacity);
        break;
    default: if (capacity) output[0] = 0; break;
    }
}
void GeneratorEditor::limit() {
    if (draft_.settings.arbitrary()) return; // Its own rate: the other shapes' frequency is kept as it is.
    const uint64_t maximum = Caps::maximumMillihertz(draft_.settings.shape, Caps::limitLevel(draft_.settings), timerHz_);
    if (Caps::Levels) { // The sweep's ends within the DAC's reach (its points a cycle at the highest).
        const uint32_t top = uint32_t(std::min<uint64_t>(maximum / 1000, 10000000));
        auto &s = draft_.settings;
        if (top && s.sweepStartHz > top) { s.sweepStartHz = top; draft_.clamped = true; }
        if (top && s.sweepStopHz > top) { s.sweepStopHz = top; draft_.clamped = true; }
    }
    if (!draft_.settings.sweeping() && generator::Frequency::millihertz(draft_.settings.frequencyHz) > maximum) {
        draft_.settings.frequencyHz = generator::Frequency::rational(maximum); draft_.clamped = true;
    }
    if (Caps::Amplitude) {
        const uint16_t top = Caps::amplitudeLimitMillivolts(draft_.settings.shape, generator::Frequency::millihertz(draft_.settings.frequencyHz));
        if (draft_.settings.amplitudeMillivolts > top) { draft_.settings.amplitudeMillivolts = top; draft_.amplitudeClamped = true; }
    }
}
// DAC codes in millivolts at the output: 4095 codes are the full scale (the user calibration, 2.54 V as measured).
unsigned GeneratorEditor::millivolts(unsigned codes) const {
    return (codes * unsigned(draft_.settings.fullScaleMillivolts) + 2047) / 4095;
}
// One 0.05 V step as DAC codes (at least one).
int GeneratorEditor::voltStep() const {
    return std::max(1, int((50U * 4095U + draft_.settings.fullScaleMillivolts / 2) / draft_.settings.fullScaleMillivolts));
}
// The Level becomes Custom: its codes are the amplitude (span) and the offset (centre), moved together
// inside 0..4095 with the span kept.
void GeneratorEditor::shiftCodes(int span, int centre) {
    const auto codes = generator::Levels::codes(draft_.settings);
    int width = std::clamp(int(codes.maximum) - int(codes.minimum) + span, 0, 4095);
    int middle = (int(codes.maximum) + int(codes.minimum)) / 2 + centre;
    int low = middle - width / 2;
    if (low < 0) low = 0;
    if (low + width > 4095) low = 4095 - width;
    draft_.settings.minimumCode = uint16_t(low);
    draft_.settings.maximumCode = uint16_t(low + width);
    draft_.settings.level = generator::Level::Custom;
}
bool GeneratorEditor::choose(unsigned index, unsigned option) {
    if (option >= options(index)) return false;
    switch (row(index)) {
    case Row::Shape: draft_.settings.shape = generator::Shape(option); break;
    case Row::Level: draft_.settings.level = generator::Level(option); break;
    case Row::Drive: draft_.settings.squareDrive = generator::SquareDrive(option); break;
    case Row::SweepMode:
        draft_.settings.sweep = generator::SweepMode(option);
        if (option) draft_.settings.burstCycles = 0; // A sweep or a burst, not both.
        break;
    case Row::SweepDirection: draft_.settings.sweepDirection = generator::SweepDirection(option); break;
    case Row::Preset:
        if (option == Reference) { // main OUTPUT selector 0 (generator::referenceSettings): its shape, level, duty, 1 kHz.
            const auto reference = generator::referenceSettings();
            draft_.settings.shape = reference.shape; draft_.settings.level = reference.level;
            draft_.settings.dutyPermille = reference.dutyPermille;
            draft_.settings.frequencyHz = reference.frequencyHz;
        } else draft_.settings.frequencyHz = {Presets[option], 1};
        break;
    default: return false;
    }
    limit();
    return true;
}
int32_t GeneratorEditor::number(unsigned index) const {
    switch (row(index)) {
    case Row::Duty: return draft_.settings.dutyPermille;
    case Row::Amplitude: return draft_.settings.amplitudeMillivolts;
    case Row::Span: { const auto codes = generator::Levels::codes(draft_.settings); return codes.maximum - codes.minimum; }
    case Row::Centre: { const auto codes = generator::Levels::codes(draft_.settings); return (codes.maximum + codes.minimum) / 2; }
    case Row::FullScale: return draft_.settings.fullScaleMillivolts;
    case Row::SweepStart: return int32_t(draft_.settings.sweepStartHz);
    case Row::SweepStop: return int32_t(draft_.settings.sweepStopHz);
    case Row::SweepTime: return draft_.settings.sweepTenths;
    case Row::BurstCycles: return draft_.settings.burstCycles;
    case Row::BurstIdle: return draft_.settings.burstIdle;
    case Row::MinimumCode: case Row::MaximumCode: {
        const auto codes = generator::Levels::codes(draft_.settings);
        return row(index) == Row::MinimumCode ? codes.minimum : codes.maximum;
    }
    default: return 0;
    }
}
void GeneratorEditor::adjust(unsigned index, int direction) {
    if (!direction) return;
    const int step = direction > 0 ? 1 : -1;
    switch (row(index)) {
    case Row::Duty:
        if (Caps::duty(draft_.settings.shape))
            draft_.settings.dutyPermille = uint16_t(std::clamp<int>(int(draft_.settings.dutyPermille) + step * Caps::DutyStepPermille,
                                                              Caps::MinimumDutyPermille, Caps::MaximumDutyPermille));
        break;
    case Row::Amplitude:
        if (Caps::Amplitude)
            draft_.settings.amplitudeMillivolts = uint16_t(std::clamp<int>(int(draft_.settings.amplitudeMillivolts) + step * Caps::AmplitudeStepMillivolts, 0,
                Caps::amplitudeLimitMillivolts(draft_.settings.shape, generator::Frequency::millihertz(draft_.settings.frequencyHz))));
        break;
    case Row::Span: shiftCodes(step * voltStep(), 0); break;
    case Row::Centre: shiftCodes(0, step * voltStep()); break;
    case Row::FullScale:
        draft_.settings.fullScaleMillivolts = uint16_t(std::clamp<int>(int(draft_.settings.fullScaleMillivolts) + step * 50, 1000, 2600));
        break;
    case Row::SweepStart: case Row::SweepStop: {
        auto &hertz = row(index) == Row::SweepStart ? draft_.settings.sweepStartHz : draft_.settings.sweepStopHz;
        if (streams(draft_.settings)) hertz = std::clamp<uint32_t>(ladder(hertz, step), 1, 10000000);
        break;
    }
    case Row::SweepTime: {
        auto &tenths = draft_.settings.sweepTenths;
        const unsigned size = tenths + (step < 0 ? -1 : 0) < 20 ? 1 : tenths + (step < 0 ? -1 : 0) < 100 ? 5 : tenths + (step < 0 ? -1 : 0) < 600 ? 50 : 300;
        if (streams(draft_.settings)) tenths = uint16_t(std::clamp<int>(int(tenths) + step * int(size), 1, 6000));
        break;
    }
    case Row::BurstCycles:
        if (streams(draft_.settings)) {
            auto &s = draft_.settings;
            s.burstCycles = uint8_t(std::clamp<int>(int(s.burstCycles) + step, 0, int(generator::MaximumBurstCycles)));
            if (s.burstCycles) {
                s.sweep = generator::SweepMode::Off; // A sweep or a burst, not both.
                if (s.burstCycles + s.burstIdle > generator::MaximumBurstCycles) s.burstIdle = uint8_t(generator::MaximumBurstCycles - s.burstCycles);
            }
        }
        break;
    case Row::BurstIdle:
        if (streams(draft_.settings)) {
            auto &s = draft_.settings;
            const int most = s.burstCycles ? int(generator::MaximumBurstCycles) - s.burstCycles : int(generator::MaximumBurstCycles);
            s.burstIdle = uint8_t(std::clamp<int>(int(s.burstIdle) + step, 0, most));
        }
        break;
    case Row::MinimumCode: case Row::MaximumCode: {
        const auto codes = generator::Levels::codes(draft_.settings);
        draft_.settings.minimumCode = codes.minimum; draft_.settings.maximumCode = codes.maximum;
        draft_.settings.level = generator::Level::Custom;
        if (row(index) == Row::MinimumCode) draft_.settings.minimumCode = uint16_t(std::clamp<int>(int(draft_.settings.minimumCode) + step * voltStep(), 0, draft_.settings.maximumCode));
        else draft_.settings.maximumCode = uint16_t(std::clamp<int>(int(draft_.settings.maximumCode) + step * voltStep(), draft_.settings.minimumCode, 4095));
        break;
    }
    default: break;
    }
    limit();
}
void GeneratorEditor::value(unsigned index, char *output, size_t capacity) const {
    char requested[24], maximum[24];
    switch (row(index)) {
    case Row::Level:
        if (wave() && draft_.settings.arbitrary()) { i18n::copy(output, capacity, TextId::DacCodesRange); return; }
        PropertyList::value(index, output, capacity);
        return;
    case Row::Duty:
        if (Caps::duty(draft_.settings.shape)) std::snprintf(output, capacity, "%u.%u%%", draft_.settings.dutyPermille / 10, draft_.settings.dutyPermille % 10);
        else i18n::copy(output, capacity, TextId::NotAvailable);
        return;
    case Row::Amplitude: { // Nominal: the module's output voltage is not calibrated.
        if (wave() && draft_.settings.arbitrary()) { i18n::copy(output, capacity, TextId::CodesAsBytes); return; } // Kept for the other shapes.
        const unsigned top = Caps::amplitudeLimitMillivolts(draft_.settings.shape, generator::Frequency::millihertz(draft_.settings.frequencyHz));
        char set[16], most[16];
        std::snprintf(set, sizeof set, "%u.%u", draft_.settings.amplitudeMillivolts / 1000, draft_.settings.amplitudeMillivolts % 1000 / 100);
        std::snprintf(most, sizeof most, "%u.%u", top / 1000, top % 1000 / 100);
        i18n::format<TextId::AmplitudeNominal>(output, capacity, set, most);
        return;
    }
    case Row::SweepStart: case Row::SweepStop: case Row::SweepTime: case Row::BurstCycles: case Row::BurstIdle: {
        if (!streams(draft_.settings)) { i18n::copy(output, capacity, TextId::NotAvailable); return; }
        const auto &s = draft_.settings;
        if (row(index) == Row::SweepTime) std::snprintf(output, capacity, "%u.%u s", s.sweepTenths / 10, s.sweepTenths % 10);
        else if (row(index) == Row::BurstCycles) { if (s.burstCycles) std::snprintf(output, capacity, "%u", s.burstCycles); else i18n::copy(output, capacity, TextId::Off); }
        else if (row(index) == Row::BurstIdle) std::snprintf(output, capacity, "%u", s.burstIdle);
        else plot::Format::quantity(row(index) == Row::SweepStart ? s.sweepStartHz : s.sweepStopHz, "Hz", output, capacity);
        return;
    }
    case Row::SweepMode: case Row::SweepDirection:
        if (!streams(draft_.settings)) { i18n::copy(output, capacity, TextId::NotAvailable); return; }
        PropertyList::value(index, output, capacity);
        return;
    case Row::Span: case Row::Centre: case Row::MinimumCode: case Row::MaximumCode: {
        const unsigned mv = millivolts(unsigned(number(index)));
        std::snprintf(output, capacity, "%u.%02u V", mv / 1000, mv % 1000 / 10);
        return;
    }
    case Row::FullScale:
        std::snprintf(output, capacity, "%u.%02u V", draft_.settings.fullScaleMillivolts / 1000, draft_.settings.fullScaleMillivolts % 1000 / 10);
        return;
    case Row::Preset:
        plot::Format::quantity(draft_.settings.frequencyHz.value(), "Hz", output, capacity);
        return;
    case Row::File: // The loaded waveform and its file, or what MENU does.
        if (!arbitrary_.points) i18n::copy(output, capacity, TextId::AwgNone);
        else if (*arbitrary_.file) i18n::format<TextId::AwgFilePoints>(output, capacity, arbitrary_.file, i18n::Integer(long(arbitrary_.points)));
        else i18n::format<TextId::AwgUsbPoints>(output, capacity, i18n::Integer(long(arbitrary_.points)));
        return;
    case Row::Drive: case Row::OutputSettings: driveText(output, capacity); return;
    case Row::Frequency:
        if (wave() && draft_.settings.arbitrary()) { // The rate, and the frequency it repeats the loaded points at.
            plot::Format::quantity(draft_.settings.arbitrarySamplesPerSecond, "S/s", requested, sizeof requested);
            if (arbitrary_.points) {
                plot::Format::quantity(double(draft_.settings.arbitrarySamplesPerSecond) / arbitrary_.points, "Hz", maximum, sizeof maximum);
                std::snprintf(output, capacity, "%s = %s", requested, maximum);
            } else std::snprintf(output, capacity, "%s", requested);
            return;
        }
        plot::Format::quantity(draft_.settings.frequencyHz.value(), "Hz", requested, sizeof requested);
        plot::Format::quantity(Caps::maximumMillihertz(draft_.settings.shape, draft_.settings.level, timerHz_) / 1000.0, "Hz", maximum, sizeof maximum);
        i18n::format<TextId::FrequencyMaximum>(output, capacity, requested, maximum);
        return;
    default: PropertyList::value(index, output, capacity); return;
    }
}
// The choice, then the path it gives at this frequency (or the path of any other output).
void GeneratorEditor::driveText(char *output, size_t capacity) const {
    if (drives(draft_.settings))
        i18n::format<TextId::DriveNow>(output, capacity, tr(generator::Levels::DriveTexts[unsigned(draft_.settings.squareDrive) & 1]),
                                       generator::Levels::pwm(draft_.settings) ? "PWM" : "DAC");
    else std::snprintf(output, capacity, "%s", generator::Levels::pwm(draft_.settings) ? "PWM" : "DAC");
}
} // namespace openosc::ui
