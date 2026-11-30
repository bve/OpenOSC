#include "openosc/measurement/dmm/session.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>

namespace openosc::dmm {
void History::merge(Column &into, const Column &from) {
    if (into.empty()) { into = from; return; }
    into.minimum = std::min(into.minimum, from.minimum);
    into.maximum = std::max(into.maximum, from.maximum);
}
void History::push(double value, uint64_t timeUs) {
    if (!std::isfinite(value))
        return;
    const uint64_t slot = slotOf(timeUs), latest = slotOf(latestUs_);
    if (any_ && slot + Columns <= latest) return; // Older than the window.
    // A newer slot: the slots passed since the newest reading have none of their own yet.
    if (any_ && slot > latest)
        for (uint32_t k = 0; k < std::min<uint64_t>(slot - latest, Columns); ++k) columns_[(slot - k) % Columns] = Column{};
    const float reading = float(value);
    Column sample;
    sample.minimum = sample.maximum = reading;
    merge(columns_[slot % Columns], sample);
    if (!any_ || timeUs > latestUs_) latestUs_ = timeUs;
    any_ = true;
}
bool History::span(unsigned index) {
    if (index >= SpanCount) index = SpanCount - 1;
    if (index == span_) return false;
    if (!any_) { span_ = index; return true; }
    Column previous[Columns];
    std::copy(std::begin(columns_), std::end(columns_), std::begin(previous));
    const uint32_t before = SpanSeconds[span_], after = SpanSeconds[index];
    const uint64_t oldLatest = slotOf(latestUs_);
    span_ = index;
    for (auto &column : columns_) column = Column{};
    const uint64_t latest = slotOf(latestUs_);
    const uint64_t first = latest + 1 >= Columns ? latest + 1 - Columns : 0;
    uint64_t oldest = UINT64_MAX; // The first new slot with readings.
    for (unsigned i = 0; i < Columns; ++i) {
        if (oldLatest + i < Columns - 1) continue; // Before time 0.
        const uint64_t old = oldLatest + i - (Columns - 1);
        const auto &column = previous[old % Columns];
        if (column.empty()) continue;
        // Finer: only one envelope is known for the coarse column's whole time, so it is a flat step at
        // its middle over that time (thin, not a band; no slope drawn between readings never taken).
        // Its part older than the new window is dropped. Coarser: the envelopes merge.
        Column level = column;
        if (after < before) level.minimum = level.maximum = std::midpoint(column.minimum, column.maximum);
        // Both grids have Columns slots per span. Map their boundaries directly so a
        // fractional microsecond cannot introduce a sample in the preceding slot.
        uint64_t from = old * before / after, to = ((old + 1) * before - 1) / after;
        if (to > latest) to = latest;
        if (from < first) from = first;
        for (uint64_t slot = from; slot <= to; ++slot) { merge(columns_[slot % Columns], level); oldest = std::min(oldest, slot); }
    }
    any_ = oldest != UINT64_MAX;
    if (!any_) latestUs_ = 0;
    // A HOLD mark with no curve left before it is dropped too (it does not come back on a longer span).
    for (auto &mark : marks_)
        if (mark && slotOf(mark - 1) <= oldest) mark = 0;
    return true;
}
History::Window History::window(uint64_t endUs) const {
    Window view;
    if (!any_) return view;
    const uint64_t latest = slotOf(latestUs_);
    const uint64_t end = endUs > latestUs_ ? slotOf(endUs) : latest;
    if (end - latest >= Columns) return view;
    const uint64_t oldest = end >= Columns - 1 ? end - (Columns - 1) : 0;
    view.ring_ = columns_;
    view.first_ = Columns - 1 - unsigned(end - oldest);
    view.end_ = Columns - unsigned(end - latest);
    view.start_ = unsigned(oldest % Columns);
    return view;
}
const History::Column *History::Window::column(unsigned index) const {
    if (index < first_ || index >= end_) return nullptr;
    const auto &entry = ring_[(start_ + index - first_) % Columns];
    return entry.empty() ? nullptr : &entry;
}
bool History::column(unsigned index, uint64_t endUs, Column &output) const {
    const auto *entry = window(endUs).column(index);
    if (!entry) return false;
    output = *entry;
    return true;
}
} // namespace openosc::dmm
