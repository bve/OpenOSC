#include "openosc/instrument/data_access.hpp"
#include "openosc/acquisition/rolling_progress.hpp"

namespace openosc {
#if OPENOSC_BOARD == 703 && !defined(OPENOSC_GD32H737)
bool DataAccess::uartReceive(bool start) {
    if (!start) {
        if (!rx.fifo) return true;
        if (!capture_.stop(false)) return false;
        rx.end(false);
        rollingActive_ = false;
        releaseCaptureRegion();
        return true;
    }
    if (rx.fifo || !request_.rolling() || !request_.frontend.enabled[0] ||
        interleaving(request_) || !rollingActive_ || scopeHeld_ || holdPending_ ||
        zeroBusy() || recorder_.busy() || internalCapture() || store_.busy() ||
        capture_.state() != scope::FrameMailbox::State::Capturing || !stopCapture(false)) return false;
    rollingActive_ = false;
    rx.begin(reinterpret_cast<uint8_t *>(scope::AcquisitionArena::rollHistory()));
    if (!startCapture()) { rx.end(true); return false; }
    if (capture_.metadata().samplesPerSecond.value() != 1000000) {
        stopCapture(false);
        return false;
    }
    return true;
}
#endif
void DataAccess::serviceRolling(uint32_t now) {
#if OPENOSC_BOARD == 703 && !defined(OPENOSC_GD32H737)
    if (rx.fifo) {
        if (!captureRegion_ || capture_.state() != scope::FrameMailbox::State::Capturing) {
            rx.end(true);
            return;
        }
        const auto end = capture_.rollingAvailable();
        if (end <= rollingConsumed_) return;
        constexpr unsigned size = scope::AcquisitionArena::RollRingPoints;
        const auto lag = end - rollingConsumed_;
        if (lag > rx.peak) rx.peak = unsigned(lag);
        if (lag > size - 512) {
            rx.gap(unsigned(lag - (size - 512)));
            rollingConsumed_ = end - (size - 512);
        }
        scope::CaptureBuffer ring;
        scope::AcquisitionArena::roll(ring, false);
        const auto first = rollingConsumed_;
        const int threshold = request_.trigger.level;
        for (unsigned n = unsigned(end - first), i = unsigned(first); n; --n, ++i) {
            const int8_t code = int8_t(ring.lanes[i & 3][(i % size) >> 2]);
            rx.sample(code >= threshold);
        }
        rollingConsumed_ = end;
        if (capture_.rollingAvailable() - first >= size) rx.fault = 1;
        return;
    }
#endif
    if (!rollingActive_ || !active_ || stopping_ || scopeHeld_ ||
        !scopeEnabled() || captureFailed_ || store_.busy()) return;
    auto metadata=capture_.metadata();
    const auto slice=scope::RollingProgress::next(capture_.rollingAvailable(),rollingConsumed_,metadata.ring);
    if (slice.count) {
        if (slice.overflow) { rolling_.reset(); rollingLost_=true; }
        metadata.origin=uint32_t(slice.first%metadata.ring);
        metadata.samples=slice.count;
        metadata.timestampUs+=uint64_t(double(slice.first)*1000000/metadata.samplesPerSecond.value());
        scope::CaptureBuffer ring;
        scope::AcquisitionArena::roll(ring, metadata.layout == scope::Layout::InterleavedCh1);
        const uint16_t *banks[4]={ring.lanes[0],ring.lanes[1],ring.lanes[2],ring.lanes[3]};
        const scope::FrameView frame(metadata,banks,ring.wordsPerLane());
        if (!rolling_.append(frame)) {
            stopCapture(false); captureFailed_=true; captureRetryAt_=now+CaptureRetryMs; status_=DataStatus::HardwareError; return;
        }
        if (rolling_.size()==rolling_.capacity()) rollingLost_=false;
        status_=rollingLost_ ? DataStatus::Overflow : DataStatus::Ok;
    }
    if (!rolling_.size() || rollingConsumed_==rollingPublished_ || !store_.writable() || uint32_t(now-rollingAt_)<16) return;
    const auto snapshot=rolling_.snapshot();
    metadata=snapshot.metadata(); metadata.sequence=++sequence_;
    const uint16_t *banks[]={snapshot.bank(0),nullptr,nullptr,nullptr};
    if (store_.beginLinear({metadata,banks,rolling_.capacity()},now)) {
        rollingAt_=now; rollingPublished_=rollingConsumed_;
    }
}
} // namespace openosc
