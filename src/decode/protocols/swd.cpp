#include "openosc/decode/protocols/swd.hpp"

namespace openosc::decoding::protocols {
namespace {
constexpr uint32_t MinHalfPeriod = (MinPointsPerBit + 1) / 2;
}

bool SwdDecoder::configure(const SwdOptions &options) {
    options_ = options;
    configured_ = options.valid();
    return configured_;
}

void SwdDecoder::start(ResultSet &result, int level) {
    writer_.reset();
    queue_.reset(options_.windowPoints, options_.clockChannel);
    lastEdge_ = requestFirst_ = frameLast_ = shift_ = dataShift_ = candidateFirst_ = 0;
    frameFlags_ = 0;
    requestBits_ = ackShift_ = dataBits_ = remaining_ = ack_ = request_ = 0;
    candidate_ = 0; candidateFlags_ = 0;
    for (auto &index : bitIndices_) index = 0;
    clock_ = data_ = -1;
    state_ = State::Hunt;
    seenEdge_ = low_ = dataParity_ = false;
    initialLevel(0, level);
    result.initialLevel = int8_t(level);
}

void SwdDecoder::initialLevel(uint8_t channel, int level) {
    const int8_t value = int8_t(level < 0 ? -1 : level ? 1 : 0);
    if (channel == options_.clockChannel) clock_ = value;
    if (channel == options_.dataChannel) data_ = value;
}

void SwdDecoder::feed(const Transition *transitions, unsigned count, ResultSet &result) {
    if (!configured_) return;
    CoincidenceQueue::Item item;
    for (unsigned i = 0; i < count; ++i) {
        if (queue_.full() && queue_.pop(item, CoincidenceQueue::Pop::Full)) process(item, result);
        queue_.push(transitions[i]);
        while (queue_.pop(item, CoincidenceQueue::Pop::Ready)) process(item, result);
    }
}

void SwdDecoder::process(const CoincidenceQueue::Item &item, ResultSet &result) {
    if (item.t.channel == options_.clockChannel) clock(item.t, item.ambiguous, result);
    else if (item.t.channel == options_.dataChannel) data_ = int8_t(item.t.level ? 1 : 0);
}

void SwdDecoder::clock(const Transition &t, bool ambiguous, ResultSet &result) {
    const int8_t level = int8_t(t.level ? 1 : 0);
    if (clock_ < 0) clock_ = int8_t(level ^ 1);
    if (level == clock_) return;
    clock_ = level;
    if (seenEdge_ && t.index - lastEdge_ < MinHalfPeriod) low_ = true;
    lastEdge_ = t.index;
    seenEdge_ = true;
    if (!level) return;
    sample(data_ > 0 ? 1u : 0u, t.index, ambiguous || data_ < 0, result);
    low_ = false;
}

void SwdDecoder::sample(unsigned value, uint32_t index, bool ambiguous, ResultSet &result) {
    if (state_ == State::Hunt) {
        requestBit(value, index, ambiguous, result);
        return;
    }
    if (state_ == State::Candidate) {
        candidateFlags_ |= ambiguous ? Ambiguous : 0;
        if (value) {
            begin(candidateFirst_, candidate_, candidateFlags_, result);
            // The look-ahead bit is the first turnaround cycle itself.
            remaining_ = uint8_t(options_.turnaroundCycles - 1u);
            state_ = remaining_ ? State::TurnaroundAck : State::Ack;
            if (state_ == State::Ack) ackShift_ = 0;
            return;
        }
        // The look-ahead bit rejected the candidate. Keep the candidate's last seven bits and
        // reprocess this bit, so a valid request immediately following it is not lost.
        shift_ = candidate_ >> 1;
        for (unsigned i = 0; i + 1 < RequestBits; ++i) bitIndices_[i] = bitIndices_[i + 1];
        requestBits_ = RequestBits - 1;
        requestFirst_ = bitIndices_[0];
        state_ = State::Hunt;
        requestBit(value, index, ambiguous, result);
        return;
    }
    frameLast_ = index;
    if (ambiguous) frameFlags_ |= Ambiguous;
    if (low_) frameFlags_ |= FsLow;
    switch (state_) {
    case State::Candidate: break; // Handled above; kept for exhaustive compiler diagnostics.
    case State::TurnaroundAck:
        if (ambiguous) candidateFlags_ |= Ambiguous;
        if (low_) candidateFlags_ |= FsLow;
        if (remaining_ && --remaining_ == 0) { state_ = State::Ack; ackShift_ = 0; }
        break;
    case State::Ack:
        if (ambiguous) candidateFlags_ |= Ambiguous;
        if (low_) candidateFlags_ |= FsLow;
        // SWD transmits ACK[0], ACK[1], ACK[2] least-significant bit first.
        ackShift_ = uint8_t(ackShift_ | ((value & 1u) << remaining_));
        if (++remaining_ == AckBits) {
            ack_ = ackShift_;
            begin(candidateFirst_, candidate_, candidateFlags_, result);
            auto &event = writer_.edit(result);
            event.aux = uint32_t(ack_) | (uint32_t(RequestBits + AckBits) << 8) |
                        (event.aux & (0xFFu << GroupShift));
            if (ack_ != AckOk) {
                frameFlags_ |= NoAck;
                remaining_ = options_.turnaroundCycles;
                state_ = State::TurnaroundNext;
            } else if (read(event)) {
                dataBits_ = 0; dataShift_ = 0; dataParity_ = false; state_ = State::Data;
            } else {
                remaining_ = options_.turnaroundCycles;
                state_ = State::TurnaroundWrite;
            }
        }
        break;
    case State::TurnaroundWrite:
        if (remaining_ && --remaining_ == 0) { dataBits_ = 0; dataShift_ = 0; dataParity_ = false; state_ = State::Data; }
        break;
    case State::Data:
        if (dataBits_ < 32) dataShift_ |= uint32_t(value) << dataBits_;
        else dataParity_ = bool(value);
        if (++dataBits_ == DataBits) {
            if (dataParity_ != (__builtin_popcount(dataShift_) & 1u)) frameFlags_ |= ParityError;
            const uint32_t aux = uint32_t(ack_) | (uint32_t(RequestBits + AckBits + DataBits) << 8);
            auto &event = writer_.edit(result);
            event.aux = aux | (event.aux & (0xFFu << GroupShift));
            writer_.push(result, uint16_t(dataShift_), frameLast_, frameLast_);
            writer_.push(result, uint16_t(dataShift_ >> 16), frameLast_, frameLast_);
            remaining_ = options_.turnaroundCycles;
            state_ = State::TurnaroundNext;
        }
        break;
    case State::TurnaroundNext:
        if (remaining_ && --remaining_ == 0) {
            close(frameLast_, frameFlags_, result);
            state_ = State::Hunt;
            requestBits_ = 0; shift_ = 0;
        }
        break;
    case State::Hunt: break;
    }
}

void SwdDecoder::requestBit(unsigned value, uint32_t index, bool ambiguous, ResultSet &result) {
    if (!requestBits_) requestFirst_ = index;
    shift_ |= uint32_t(value & 1u) << requestBits_;
    bitIndices_[requestBits_] = index;
    ++requestBits_;
    if (requestBits_ < RequestBits) return;
    const uint8_t request = uint8_t(shift_);
    if (validRequest(request)) {
        candidate_ = request;
        candidateFirst_ = requestFirst_;
        candidateFlags_ = uint16_t(ambiguous ? Ambiguous : 0);
        state_ = State::Candidate;
        requestBits_ = 0; shift_ = 0;
        return;
    }
    // Keep a sliding eight-bit window. This resynchronizes after an arbitrary record prefix without
    // mistaking every idle-high bit for a new frame.
    shift_ >>= 1;
    for (unsigned i = 0; i + 1 < RequestBits; ++i) bitIndices_[i] = bitIndices_[i + 1];
    requestBits_ = RequestBits - 1;
    requestFirst_ = bitIndices_[0];
    if (ambiguous) frameFlags_ |= Ambiguous;
}

bool SwdDecoder::validRequest(uint8_t request) const {
    if (!(request & 1u) || (request & (1u << 6)) || !(request & (1u << 7))) return false;
    unsigned parity = 0;
    for (unsigned bit = 1; bit <= 4; ++bit) parity ^= (request >> bit) & 1u;
    return parity == bool((request >> 5) & 1u); // Even parity over APnDP, RnW and A[3:2].
}

void SwdDecoder::begin(uint32_t index, uint8_t request, uint16_t flags, ResultSet &result) {
    DecodeEvent header;
    header.kind = SwdFrame;
    header.first = header.last = index;
    header.field = request;
    header.format = makeFormat(DecodeEvent::Words16, 16);
    header.aux = uint32_t(RequestBits) | uint32_t(writer_.nextGroup()) << GroupShift;
    header.flags = flags;
    writer_.begin(result, header);
    request_ = request;
    frameFlags_ = flags;
    frameLast_ = index;
}

void SwdDecoder::close(uint32_t last, uint16_t flags, ResultSet &result) {
    if (!writer_.active()) return;
    writer_.end(result, last, flags);
}

void SwdDecoder::finish(uint32_t samples, ResultSet &result) {
    if (!configured_) return;
    CoincidenceQueue::Item item;
    while (queue_.pop(item, CoincidenceQueue::Pop::End)) process(item, result);
    if (writer_.active()) close(frameLast_, uint16_t(frameFlags_ | DecodeEvent::Cut), result);
    clampToRecord(result, samples);
}
} // namespace openosc::decoding::protocols
