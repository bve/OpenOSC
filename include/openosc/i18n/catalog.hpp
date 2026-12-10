#pragma once
#include "openosc/i18n/text_id.hpp"

namespace openosc::i18n {
// The generated tables (src/i18n/catalog.cpp, scripts/i18n.py): per language its code, its own name,
// a blob of NUL-terminated UTF-8 texts, for every TextId the offset of its full variant in that blob,
// and for the few TextIds whose short or compact variant differs a row {id, short, compact}, ordered
// by id (16 or 32 bits each). Every table is constant: it stays in flash.
inline constexpr unsigned VariantCount = 3;
struct Catalog {
    const char *code, *name;
    const char *text;
    uint32_t textBytes;
    const void *offsets, *variants;
    uint16_t variantCount;
    uint8_t offsetBytes;
};
extern const Catalog Catalogs[];
extern const unsigned CatalogCount;
} // namespace openosc::i18n
