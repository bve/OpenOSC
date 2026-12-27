#pragma once
#include "openosc/companion/protocol.hpp"

namespace openosc::companion::files {
constexpr unsigned PathBytes = 512;
constexpr unsigned Chunk = Payload - 3;
// A FileExchange with no acknowledgement uses ID and status zero before the grant.
// With a two-byte acknowledgement, the optional little-endian uint16 grants file bytes.
// Legacy peers ignore the grant. Long replies use the usual result, ID, and operation prefix.
constexpr unsigned MaxWriteChunk = 512;
static_assert(MaxWriteChunk + 3 <= LongPayload);
inline unsigned writeChunk(unsigned grant) {
    if (grant < Chunk) return Chunk;
    return grant < MaxWriteChunk ? grant : MaxWriteChunk;
}
enum class Operation : uint8_t {
    Path, List, Next, Name, Download, Read, Upload, Write, Commit, Close, MakeDirectory, Remove, Rename, Install, CheckInstall
};
enum class Status : uint8_t { Ok, End, Invalid, Missing, Exists, Denied, Busy, Full, Io, Skip, InvalidImage, InstallUnsupported };
}
