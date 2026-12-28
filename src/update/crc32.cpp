#include "openosc/update/crc32.hpp"
#include <cstring>

namespace openosc {
namespace {
struct Table {
    uint32_t entry[256];
    constexpr Table() : entry() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (unsigned bit = 0; bit < 8; ++bit) c = (c >> 1) ^ ((c & 1) ? 0xedb88320U : 0U);
            entry[i] = c;
        }
    }
};
constexpr Table table; // A byte a step: the boot's image checks were 8 shifts a byte.
}
void Crc32::update(const void* data, size_t size) {
    auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t c = state_;
    const auto advance = [](uint32_t v) { return (v >> 8) ^ table.entry[v & 0xffU]; };
    if (size == 1) { // RAW capture feeds the checksum a code at a time.
        state_ = advance(c ^ *bytes);
        return;
    }
    // Fold four input bytes into the state before shifting each through the same table.
    // memcpy accepts unaligned buffers and compiles to a single word load on Cortex-M7.
    while (size >= 4) {
        uint32_t word;
        std::memcpy(&word, bytes, sizeof word);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        word = __builtin_bswap32(word);
#endif
        c = advance(advance(advance(advance(c ^ word))));
        bytes += 4;
        size -= 4;
    }
    while (size--) c = advance(c ^ *bytes++);
    state_ = c;
}
uint32_t Crc32::compute(const void* data, size_t size) {
    Crc32 crc;
    crc.update(data, size);
    return crc.value();
}
}

