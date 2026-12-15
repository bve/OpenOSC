#pragma once
#include "openosc/decode/protocols/types.hpp"

namespace openosc::decoding::protocols {
// Serial Wire Debug (Arm Debug Interface v5): SWCLK on one line and the bidirectional SWDIO on the
// other. A transfer is sampled on SWCLK's rising edge. The decoder infers SWDIO ownership from the
// protocol's turnaround slots; it does not require a separate direction trace.
struct SwdOptions {
    uint8_t clockChannel = 0, dataChannel = 1;
    uint32_t windowPoints = 1;
    uint8_t turnaroundCycles = 1;
    bool valid() const {
        return clockChannel <= 1 && dataChannel <= 1 && clockChannel != dataChannel && windowPoints &&
               turnaroundCycles >= 1 && turnaroundCycles <= 4;
    }
};

// One SwdFrame event covers an SWD request, its ACK and (for an ACK-OK transfer) the data word.
//   field  request byte, in the wire's LSB-first representation (start, APnDP, RnW, A2, A3, parity,
//          stop, park); the accessors below expose its fields.
//   aux    bits 0-2 ACK, bits 8-15 number of sampled transfer bits, bits 24-31 segment group.
//   payload two Words16 elements for an ACK-OK transfer, little endian, or none for an error/incomplete
//          transfer. A SwdFragment is reserved for a record cut before a complete request is found.
// Flags: ParityError for request or data parity, NoAck for WAIT/FAULT/PROTOCOL ACKs, Framing for an
// invalid request, Ambiguous for edges in the two-line uncertainty window, FsLow for a short clock
// half-period and Cut when the record ends inside a transfer.
class SwdDecoder final : public ProtocolDecoder {
public:
    static constexpr unsigned RequestBits = 8, AckBits = 3, DataBits = 33;
    static constexpr uint8_t AckOk = 1, AckWait = 2, AckFault = 4, AckProtocol = 7;
    bool configure(const SwdOptions &options);
    void start(ResultSet &result, int initialLevel) override;
    void initialLevel(uint8_t channel, int level);
    void feed(const Transition *transitions, unsigned count, ResultSet &result) override;
    void finish(uint32_t samples, ResultSet &result) override;
    uint32_t dropped() const { return writer_.dropped(); }
    uint32_t windowOverflows() const { return queue_.overflows(); }
    static uint8_t request(const DecodeEvent &e) { return uint8_t(e.field); }
    static bool apnDP(const DecodeEvent &e) { return request(e) & (1u << 1); }
    static bool read(const DecodeEvent &e) { return request(e) & (1u << 2); }
    static unsigned address(const DecodeEvent &e) { return (request(e) >> 3 & 3u) * 4u; }
    static unsigned ack(const DecodeEvent &e) { return e.aux & 7u; }
    static unsigned bits(const DecodeEvent &e) { return e.aux >> 8 & 0xFFu; }
    static bool complete(const DecodeEvent &e) { return bits(e) == RequestBits + AckBits + DataBits; }

private:
    enum class State : uint8_t { Hunt, Candidate, TurnaroundAck, Ack, TurnaroundWrite, Data, TurnaroundNext };
    void process(const CoincidenceQueue::Item &item, ResultSet &result);
    void clock(const Transition &t, bool ambiguous, ResultSet &result);
    void sample(unsigned value, uint32_t index, bool ambiguous, ResultSet &result);
    void requestBit(unsigned value, uint32_t index, bool ambiguous, ResultSet &result);
    void begin(uint32_t index, uint8_t request, uint16_t flags, ResultSet &result);
    void close(uint32_t last, uint16_t flags, ResultSet &result);
    bool validRequest(uint8_t request) const;
    SwdOptions options_;
    CoincidenceQueue queue_;
    EventWriter writer_;
    uint32_t lastEdge_ = 0, requestFirst_ = 0, frameLast_ = 0, shift_ = 0, dataShift_ = 0, candidateFirst_ = 0;
    uint16_t frameFlags_ = 0;
    uint8_t requestBits_ = 0, ackShift_ = 0, dataBits_ = 0, remaining_ = 0, ack_ = 0, request_ = 0, candidate_ = 0;
    int8_t clock_ = -1, data_ = -1;
    State state_ = State::Hunt;
    bool configured_ = false, seenEdge_ = false, low_ = false, dataParity_ = false;
    uint16_t candidateFlags_ = 0;
    uint32_t bitIndices_[RequestBits] = {};
};
} // namespace openosc::decoding::protocols
