#include "staged.hpp"
#include "boot.hpp"
#include "watchdog.hpp"
#include "esp_ota_ops.h"
#include "esp_rom_crc.h"
#include "miniz.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace openosc::companion::ota {
namespace {
struct Free { void operator()(void *p) const { std::free(p); } };
template<class T> using Buffer = std::unique_ptr<T, Free>;
constexpr size_t Block = 4096;

bool crcMatches(const esp_partition_t *slot, const Staged &s, uint8_t *in) {
    uint32_t crc = 0;
    for (size_t at = 0; at < s.packed;) {
        const size_t take = std::min(Block, size_t(s.packed - at));
        if (esp_partition_read(slot, s.offset + at, in, take) != ESP_OK) return false;
        crc = esp_rom_crc32_le(crc, in, take);
        at += take;
        Watchdog::feed();
    }
    return crc == s.crc;
}
// Inflate the staged deflate into the slot: the writes end below its offset, so a power loss leaves it whole.
bool inflate(const esp_partition_t *slot, const Staged &s, uint8_t *in) {
    Buffer<tinfl_decompressor> state(static_cast<tinfl_decompressor *>(std::malloc(sizeof(tinfl_decompressor))));
    Buffer<uint8_t> window(static_cast<uint8_t *>(std::malloc(TINFL_LZ_DICT_SIZE)));
    esp_ota_handle_t update;
    if (!state || !window || esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &update) != ESP_OK) return false;
    tinfl_init(state.get());
    size_t read = 0, have = 0, used = 0, out = 0, written = 0;
    for (;;) {
        if (used == have && read < s.packed) {
            have = std::min(Block, size_t(s.packed - read));
            if (esp_partition_read(slot, s.offset + read, in, have) != ESP_OK) break;
            read += have;
            used = 0;
        }
        size_t inBytes = have - used, outBytes = TINFL_LZ_DICT_SIZE - out;
        const auto status = tinfl_decompress(state.get(), in + used, &inBytes, window.get(), window.get() + out, &outBytes,
                                             read < s.packed ? TINFL_FLAG_HAS_MORE_INPUT : 0);
        used += inBytes;
        if (outBytes && esp_ota_write(update, window.get() + out, outBytes) != ESP_OK) break;
        written += outBytes;
        out = (out + outBytes) & (TINFL_LZ_DICT_SIZE - 1);
        Watchdog::feed();
        if (status == TINFL_STATUS_DONE) return written == s.application && esp_ota_end(update) == ESP_OK;
        if (status < TINFL_STATUS_DONE) break;
    }
    esp_ota_abort(update);
    return false;
}
}

bool installStaged() {
    if (*static_cast<const volatile char *>(StagedMarker) != 'O') return false; // Keeps the marker in this image.
    const auto *slot = companion();
    if (!slot || slot->erase_size != Block) return false;
    const size_t record = slot->size - Block;
    Staged s{};
    if (esp_partition_read(slot, record, &s, sizeof s) != ESP_OK || s.magic != StagedMagic || s.check != stagedCheck(s))
        return false;
    Buffer<uint8_t> in(static_cast<uint8_t *>(std::malloc(Block)));
    const bool fits = s.packed && s.offset % Block == 0 && s.offset + s.packed <= record && s.application <= s.offset;
    const bool installed = in && fits && crcMatches(slot, s, in.get()) && inflate(slot, s, in.get());
    // Done or unusable: Recovery's web page remains the way back.
    esp_partition_erase_range(slot, record, Block);
    return installed;
}

bool recoveryStages() {
    const auto *partition = recovery();
    constexpr size_t Marker = sizeof StagedMarker - 1;
    Buffer<char> chunk(static_cast<char *>(std::malloc(Block + Marker)));
    if (!partition || !chunk) return false;
    // Each block after the last bytes of the one before, so that a marker across two blocks is found too.
    for (size_t at = 0, kept = 0; at < partition->size; at += Block) {
        const size_t take = std::min(Block, size_t(partition->size - at));
        if (esp_partition_read(partition, at, chunk.get() + kept, take) != ESP_OK) return false;
        const size_t length = kept + take;
        if (std::search(chunk.get(), chunk.get() + length, StagedMarker, StagedMarker + Marker) != chunk.get() + length) return true;
        kept = std::min(Marker, length);
        std::memmove(chunk.get(), chunk.get() + length - kept, kept);
        Watchdog::feed();
    }
    return false;
}
}
