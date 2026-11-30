#include "openosc/update/image_check.hpp"
#include "openosc/update/crc32.hpp"
#include "openosc/storage/font_pack_file.hpp"
#include <cstring>

namespace openosc {
// Format 2: its header, then the image header inside it.
const char* ImageCheck::readPackage(FIL& file, uint32_t bytes) {
    std::memcpy(&package_, &image_, sizeof package_);
    ImageError result = PackageValidator::header(package_, bytes);
    if (result != ImageError::None) return ImageValidator::message(result);
    UINT count = 0;
    if (f_lseek(&file, package_.imageOffset) != FR_OK || f_read(&file, &image_, sizeof image_, &count) != FR_OK
        || count != sizeof image_) return "CANNOT READ IMAGE FILE";
    result = ImageValidator::header(image_, package_.imageBytes);
    if (result != ImageError::None) return ImageValidator::message(result);
    payloadOffset_ = package_.imageOffset + sizeof image_;
    return nullptr;
}
// The program: its vectors and CRC (a raw BIN's against its board marker), and for format 2 the CRC
// of the whole image as the package lists it.
const char* ImageCheck::checkPayload(FIL& file) {
    UINT count = 0;
    const uint32_t bytes = f_size(&file);
    ImageTrailer trailer{};
    if (raw()) {
        if (f_lseek(&file, bytes - sizeof trailer) != FR_OK
            || f_read(&file, &trailer, sizeof trailer, &count) != FR_OK || count != sizeof trailer)
            return "CANNOT READ BOARD MARKER";
        const ImageError result = ImageValidator::trailer(trailer, bytes);
        if (result != ImageError::None) return ImageValidator::message(result);
    }
    if (f_lseek(&file, payloadOffset_) != FR_OK) return "CANNOT SEEK IMAGE PAYLOAD";
    Crc32 crc, whole;
    const bool bundled = package_.format == PackageFormat;
    if (bundled) whole.update(&image_, sizeof image_);
    uint32_t position = 0;
    while (position < image_.payloadBytes) {
        uint32_t chunk = image_.payloadBytes - position;
        if (chunk > bufferBytes_) chunk = uint32_t(bufferBytes_);
        // A raw BIN carries its program CRC, so stop exactly where the program ends.
        if (raw() && position < trailer.programBytes && chunk > trailer.programBytes - position)
            chunk = trailer.programBytes - position;
        if (f_read(&file, buffer_, chunk, &count) != FR_OK || count != chunk)
            return "IMAGE FILE IS INCOMPLETE";
        if (!position) {
            uint32_t words[2];
            std::memcpy(words, buffer_, sizeof words);
            const ImageError result = ImageValidator::vectors(image_, words[0], words[1]);
            if (result != ImageError::None) return ImageValidator::message(result);
        }
        crc.update(buffer_, count);
        if (bundled) whole.update(buffer_, count);
        position += count;
        if (raw() && position == trailer.programBytes && crc.value() != trailer.programCrc)
            return "FULL FILE CRC FAILED";
        progress("CHECKING FILE", position, image_.payloadBytes);
    }
    if (raw()) {
        image_.payloadCrc = crc.value();
        image_.headerCrc = ImageValidator::headerCrc(image_);
    } else if (crc.value() != image_.payloadCrc) return "FULL FILE CRC FAILED";
    if (bundled && whole.value() != package_.imageCrc) return "FULL FILE CRC FAILED";
    return nullptr;
}
// Each resource's CRC; a font pack's own header too (format 1 or 2: one some application can read).
const char* ImageCheck::checkResources(FIL& file) {
    for (unsigned i = 0; i < package_.resourceCount; ++i) {
        const PackageResource& resource = package_.resources[i];
        if (f_lseek(&file, resource.offset) != FR_OK) return "CANNOT SEEK PACKAGE RESOURCE";
        Crc32 crc;
        for (uint32_t done = 0; done < resource.bytes;) {
            UINT count = 0;
            uint32_t chunk = resource.bytes - done;
            if (chunk > bufferBytes_) chunk = uint32_t(bufferBytes_);
            if (f_read(&file, buffer_, chunk, &count) != FR_OK || count != chunk)
                return "PACKAGE RESOURCE IS INCOMPLETE";
            FontPackHeader header;
            if (!done && !FontPackFile::read(buffer_, count, resource.bytes, header)) return "FONT PACK IS INVALID";
            crc.update(buffer_, count);
            done += count;
            progress("CHECKING FONTS", done, resource.bytes);
        }
        if (crc.value() != resource.crc) return "PACKAGE RESOURCE CRC FAILED";
    }
    return nullptr;
}
const char* ImageCheck::file(FIL& file, ImageFile::Kind kind) {
    UINT count = 0;
    const uint32_t bytes = f_size(&file);
    image_ = {};
    package_ = {};
    payloadOffset_ = sizeof image_;
    if (f_read(&file, &image_, sizeof image_, &count) != FR_OK) return "CANNOT READ IMAGE FILE";
    const char* message = nullptr;
    if (kind == ImageFile::Kind::Package && PackageValidator::recognizes(image_.magic, count)) {
        if (count < sizeof package_) return ImageValidator::message(ImageError::Header);
        message = readPackage(file, bytes);
    } else {
        if (bytes > sizeof image_ + layout::MaxPayload) return "IMAGE FILE IS TOO LARGE";
        const ImageError result = ImageFile::decode(image_, count, bytes, kind, payloadOffset_);
        if (result != ImageError::None) return ImageValidator::message(result);
    }
    if (!message) message = checkPayload(file);
    if (!message) message = checkResources(file);
    return message;
}
}
