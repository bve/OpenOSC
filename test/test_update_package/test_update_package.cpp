// Package format 2 (src/update/package.cpp) and the CJK font pack's file rules
// (src/storage/font_pack_file.cpp): what Recovery accepts before it reads, copies or erases anything.
#include "openosc/update/package.hpp"
#include "openosc/update/crc32.hpp"
#include "openosc/storage/font_pack_file.hpp"
#include <cstring>
#include <initializer_list>
#include <vector>
#include <unity.h>

using namespace openosc;

namespace {
constexpr uint32_t ImageBytes = sizeof(ImageHeader) + 4096, FontBytes = 5000;
PackageHeader valid() {
    PackageHeader p{};
    std::memcpy(p.magic, PackageMagic, sizeof p.magic);
    p.format = PackageFormat;
    p.headerBytes = sizeof p;
    p.boardId = layout::BoardId;
    p.imageOffset = sizeof p;
    p.imageBytes = ImageBytes;
    p.imageCrc = 0x12345678;
    p.resourceCount = 1;
    p.resources[0] = {uint32_t(ResourceKind::Fonts), uint32_t(sizeof p) + ImageBytes, FontBytes, 0xcafe};
    p.headerCrc = PackageValidator::headerCrc(p);
    return p;
}
constexpr uint32_t FileBytes = sizeof(PackageHeader) + ImageBytes + FontBytes;
ImageError checked(PackageHeader p, uint32_t bytes = FileBytes) {
    p.headerCrc = PackageValidator::headerCrc(p); // A consistent header: only its content is wrong.
    return PackageValidator::header(p, bytes);
}
// A pack header of `format` (1: 3 faces, 64 bytes; 2: 16 faces, 220 bytes) for a file of `bytes`, its
// faces of `sizes`, re-sealed with its CRC after `edit`.
std::vector<uint8_t> pack(uint32_t format, uint32_t bytes, std::vector<uint32_t> sizes = {100, 0},
                          void (*edit)(std::vector<uint8_t> &) = nullptr) {
    const uint32_t header = FontPackFile::headerBytes(format);
    std::vector<uint8_t> data(header, 0);
    auto put32 = [&](size_t at, uint32_t value) { for (unsigned i = 0; i < 4; ++i) data[at + i] = uint8_t(value >> (8 * i)); };
    std::memcpy(data.data(), "OSCFONT1", 8);
    put32(8, format);
    put32(12, header);
    put32(16, uint32_t(sizes.size()));
    put32(20, bytes);
    uint32_t offset = header;
    for (size_t i = 0; i < sizes.size() && 24 + (i + 1) * 12 <= header - 4; ++i) {
        const uint32_t size = sizes[i] ? sizes[i] : bytes - offset;
        data[24 + i * 12] = uint8_t(12 + 2 * i);
        put32(24 + i * 12 + 4, offset);
        put32(24 + i * 12 + 8, size);
        offset += size;
    }
    if (edit) edit(data);
    put32(header - 4, Crc32::compute(data.data(), header - 4));
    return data;
}
bool fontValid(const std::vector<uint8_t> &data, uint32_t bytes) {
    FontPackHeader header;
    return FontPackFile::read(data.data(), uint32_t(data.size()), bytes, header);
}
} // namespace

void setUp() {}
void tearDown() {}

void test_package_accepts_a_consistent_header() {
    const auto p = valid();
    TEST_ASSERT_EQUAL(int(ImageError::None), int(PackageValidator::header(p, FileBytes)));
    TEST_ASSERT_NOT_NULL(PackageValidator::find(p, ResourceKind::Fonts));
    auto none = valid();
    none.resourceCount = 0;
    none.resources[0] = {};
    TEST_ASSERT_EQUAL(int(ImageError::None), int(checked(none, sizeof none + ImageBytes)));
    TEST_ASSERT_NULL(PackageValidator::find(none, ResourceKind::Fonts));
}
void test_package_versions() {
    uint8_t prefix[8];
    std::memcpy(prefix, PackageMagic, 8);
    TEST_ASSERT_TRUE(PackageValidator::recognizes(prefix, 8));
    prefix[7] = '3';
    TEST_ASSERT_TRUE(PackageValidator::recognizes(prefix, 8)); // A later format: named, then refused.
    TEST_ASSERT_FALSE(PackageValidator::recognizes(ImageMagic, 8)); // Format 1 keeps its own path.
    TEST_ASSERT_FALSE(PackageValidator::recognizes(prefix, 7));
    auto p = valid();
    p.magic[7] = '3';
    TEST_ASSERT_EQUAL(int(ImageError::Format), int(checked(p)));
    p = valid();
    p.format = 3;
    TEST_ASSERT_EQUAL(int(ImageError::Format), int(checked(p)));
    p = valid();
    p.magic[0] = 'X';
    TEST_ASSERT_EQUAL(int(ImageError::Header), int(checked(p)));
}
void test_package_rejects_corrupt_or_foreign_headers() {
    auto p = valid();
    p.imageCrc ^= 1; // Not re-sealed: the header's own CRC fails.
    TEST_ASSERT_EQUAL(int(ImageError::HeaderCrc), int(PackageValidator::header(p, FileBytes)));
    p = valid();
    p.boardId ^= 1;
    TEST_ASSERT_EQUAL(int(ImageError::Board), int(checked(p)));
    p = valid();
    p.headerBytes = 1024;
    TEST_ASSERT_EQUAL(int(ImageError::Header), int(checked(p)));
    p = valid();
    p.reserved[3] = 1;
    TEST_ASSERT_EQUAL(int(ImageError::Header), int(checked(p)));
    TEST_ASSERT_EQUAL(int(ImageError::Header), int(checked(valid(), sizeof(PackageHeader) - 1)));
}
void test_package_rejects_bad_layouts() {
    TEST_ASSERT_EQUAL(int(ImageError::Range), int(checked(valid(), FileBytes + 1)));
    TEST_ASSERT_EQUAL(int(ImageError::Range), int(checked(valid(), FileBytes - 1)));
    auto p = valid();
    p.imageOffset += 16;
    TEST_ASSERT_EQUAL(int(ImageError::Range), int(checked(p)));
    p = valid();
    p.imageBytes = sizeof(ImageHeader) + 4;
    TEST_ASSERT_EQUAL(int(ImageError::Range), int(checked(p)));
    p = valid();
    p.imageBytes = sizeof(ImageHeader) + layout::MaxPayload + 16;
    TEST_ASSERT_EQUAL(int(ImageError::Range), int(checked(p)));
    p = valid();
    p.resources[0].offset += 1; // A gap: no byte may lie between the parts.
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p, FileBytes + 1)));
    p = valid();
    p.resources[0].kind = 7;
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p)));
    p = valid();
    p.resources[0].bytes = 0;
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p, FileBytes - FontBytes)));
    p = valid();
    p.resources[0].bytes = MaxResourceBytes + 1;
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p, FileBytes - FontBytes + MaxResourceBytes + 1)));
    p = valid();
    p.resourceCount = MaxResources + 1;
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p)));
    p = valid();
    p.resources[1] = p.resources[0]; // Listed past the count.
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p)));
    p = valid();
    p.resourceCount = 2;
    p.resources[1] = {uint32_t(ResourceKind::Fonts), FileBytes, 10, 1}; // The same kind twice.
    TEST_ASSERT_EQUAL(int(ImageError::Resource), int(checked(p, FileBytes + 10)));
}
void test_font_pack_header() {
    for (uint32_t format : {1u, 2u}) {
        const auto data = pack(format, 1000);
        FontPackHeader header;
        TEST_ASSERT_TRUE(FontPackFile::read(data.data(), uint32_t(data.size()), 1000, header));
        TEST_ASSERT_EQUAL(format, header.format);
        TEST_ASSERT_EQUAL(2, header.faceCount);
        TEST_ASSERT_EQUAL(100, header.faces[0].bytes);
        TEST_ASSERT_EQUAL(data.size() + 100, header.faces[1].offset);
        TEST_ASSERT_FALSE(fontValid(data, 1001));                                  // Another file size.
        TEST_ASSERT_FALSE(FontPackFile::read(data.data(), uint32_t(data.size()) - 1, 1000, header)); // Header not all read.
        auto damaged = data;
        damaged[30] ^= 1;
        TEST_ASSERT_FALSE(fontValid(damaged, 1000)); // Its CRC.
        TEST_ASSERT_FALSE(fontValid(pack(format, 1000, {100, 50}), 1000)); // Faces short of the file.
        TEST_ASSERT_FALSE(fontValid(pack(format, 1000, {0}, [](std::vector<uint8_t> &d) { d[28] ^= 1; }), 1000)); // Gap.
        TEST_ASSERT_FALSE(fontValid(pack(format, 1000, {100, 0}, [](std::vector<uint8_t> &d) { d[24 + 12 + 8] = 0;
            d[24 + 12 + 9] = 0; d[24 + 12 + 10] = 0; d[24 + 12 + 11] = 0; }), 1000));   // An empty face.
        TEST_ASSERT_FALSE(fontValid(pack(format, 1000, {100, 0}, [](std::vector<uint8_t> &d) { d[24 + 2] = 2; }), 1000)); // Flags.
        TEST_ASSERT_FALSE(fontValid(pack(format, 1000, {100, 0}, [](std::vector<uint8_t> &d) { d[24 + 2 * 12] = 14; }), 1000));
        TEST_ASSERT_FALSE(fontValid(pack(format, 1000, {100, 0}, [](std::vector<uint8_t> &d) { d[16] = 0; }), 1000)); // No face.
        for (uint32_t shorter : {0u, 1u, uint32_t(data.size()) - 1}) // Shorter than its header: no underflow.
            TEST_ASSERT_FALSE(fontValid(pack(format, shorter, {}), shorter));
    }
    // Format 1 holds 3 faces, format 2 16; formats 0 and 3 are unknown.
    TEST_ASSERT_TRUE(fontValid(pack(1, 1000, {100, 100, 0}), 1000));
    TEST_ASSERT_FALSE(fontValid(pack(1, 1000, {100, 100, 0}, [](std::vector<uint8_t> &d) { d[16] = 4; }), 1000));
    std::vector<uint32_t> sixteen(15, 100);
    sixteen.push_back(0); // The rest of the file.
    TEST_ASSERT_TRUE(fontValid(pack(2, 4000, sixteen), 4000));
    TEST_ASSERT_FALSE(fontValid(pack(2, 4000, sixteen, [](std::vector<uint8_t> &d) { d[16] = 17; }), 4000));
    TEST_ASSERT_EQUAL(0, FontPackFile::headerBytes(0));
    TEST_ASSERT_EQUAL(0, FontPackFile::headerBytes(3));
    TEST_ASSERT_FALSE(fontValid(pack(2, 1000, {100, 0}, [](std::vector<uint8_t> &d) { d[8] = 3; }), 1000));
    FontPackHeader none;
    TEST_ASSERT_FALSE(FontPackFile::read(nullptr, 0, 0, none));
}
void test_font_pack_names() {
    char path[FontPackFile::PathBytes];
    TEST_ASSERT_TRUE(FontPackFile::path(0x0366166B, 1, path, sizeof path)); // Earlier firmware's CJK pack.
    TEST_ASSERT_EQUAL_STRING("/openosc/FONTS/CJK-0366166B.FNT", path);
    TEST_ASSERT_TRUE(FontPackFile::path(0x7B899344, 2, path, sizeof path));
    TEST_ASSERT_EQUAL_STRING("/openosc/FONTS/LNG-7B899344.FNT", path);
    TEST_ASSERT_FALSE(FontPackFile::path(0x7B899344, 2, path, sizeof path - 1));
    TEST_ASSERT_FALSE(FontPackFile::path(0x7B899344, 3, path, sizeof path));
    TEST_ASSERT_TRUE(FontPackFile::published("CJK-0366166B.FNT"));
    TEST_ASSERT_TRUE(FontPackFile::published("lng-7b899344.fnt"));
    TEST_ASSERT_TRUE(FontPackFile::published("cjk-0366166b.fnt"));
    for (const char *other : {"LNG.TMP", "CJK-0366166B.FNT.TMP", "CJK-0366166G.FNT", "CJK_0366166B.FNT", "XJK-0366166B.FNT", "LNGX7B899344.FNT", ""})
        TEST_ASSERT_FALSE(FontPackFile::published(other));
}
void test_font_pack_guards_its_directory() {
    for (const char *guarded : {"/openosc", "/openosc/", "/openosc/FONTS", "/openosc/fonts/CJK-0366166B.FNT", "/OPENOSC/FONTS/x"})
        TEST_ASSERT_TRUE_MESSAGE(FontPackFile::guards(guarded), guarded);
    for (const char *free : {"/openosc/FONTSX", "/openosc/UPDATE/a.OSC", "/openosc/FONT", "/", "", "/other"})
        TEST_ASSERT_FALSE_MESSAGE(FontPackFile::guards(free), free);
    TEST_ASSERT_FALSE(FontPackFile::guards(nullptr));
}

// The standard CRC-32 check string, including a split inside a word and empty chunks.
void test_crc32_at_every_alignment_and_split() {
    alignas(4) uint8_t bytes[12];
    for (unsigned offset = 0; offset < 4; ++offset) {
        auto *data = bytes + offset;
        std::memcpy(data, "123456789", 9);
        for (unsigned split = 0; split <= 9; ++split) {
            Crc32 crc;
            crc.update(data, split);
            crc.update(data + split, 9 - split);
            TEST_ASSERT_EQUAL_HEX32(0xcbf43926U, crc.value());
        }
    }
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_crc32_at_every_alignment_and_split);
    RUN_TEST(test_package_accepts_a_consistent_header);
    RUN_TEST(test_package_versions);
    RUN_TEST(test_package_rejects_corrupt_or_foreign_headers);
    RUN_TEST(test_package_rejects_bad_layouts);
    RUN_TEST(test_font_pack_header);
    RUN_TEST(test_font_pack_names);
    RUN_TEST(test_font_pack_guards_its_directory);
    return UNITY_END();
}
