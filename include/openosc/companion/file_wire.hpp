#pragma once
#include "openosc/companion/protocol.hpp"

namespace openosc::companion::files {
constexpr unsigned PathBytes = 512;
constexpr unsigned Chunk = Payload - 3;
// A FileExchange with no acknowledgement uses ID and status zero before the grant.
// With a two-byte acknowledgement, the optional little-endian uint16 grants file bytes.
// Legacy peers ignore the grant. Long replies use the usual result, ID, and operation prefix.
constexpr unsigned MaxWriteChunk = 512;
// Extended Read takes a little-endian offset and maximum data length.
// Its reply starts with the usual request ID and file status.
constexpr unsigned ReadRequestBytes = 6, ShortReadBytes = Payload - 2, MaxReadBytes = 512;
static_assert(MaxReadBytes + 2 <= LongPayload);
inline unsigned readChunk(unsigned baud) {
    return baud >= 4000000 ? MaxReadBytes : baud >= 2000000 ? 256 : baud >= 1000000 ? 128 : ShortReadBytes;
}
static_assert(MaxWriteChunk + 3 <= LongPayload);
inline unsigned writeChunk(unsigned grant) {
    if (grant < Chunk) return Chunk;
    return grant < MaxWriteChunk ? grant : MaxWriteChunk;
}
enum class Operation : uint8_t {
    Path, List, Next, Name, Download, Read, Upload, Write, Commit, Close, MakeDirectory, Remove, Rename, Install, CheckInstall, ScopeState, ScopeStop
};
enum class ScopeState : uint8_t { Inactive, Stopped, Running };
enum class Status : uint8_t { Ok, End, Invalid, Missing, Exists, Denied, Busy, Full, Io, Skip, InvalidImage, InstallUnsupported };
}
