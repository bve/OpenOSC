#!/usr/bin/env python3
"""Packs a Wireless Module application .bin as WIRELESS.OSM, the file the instrument offers to install.

Copy the result to /openosc/UPDATE/ on the instrument. Format: include/openosc/companion/module_update.hpp.
"""
import argparse
import struct
import zlib

MAGIC = 0x314D534F  # "OSM1"
APP_MAGIC = 0xABCD5432  # esp_app_desc_t.magic_word
DESCRIPTOR = 24 + 8     # esp_image_header_t + esp_image_segment_header_t


def pack(image: bytes) -> bytes:
    if len(image) < DESCRIPTOR + 256 or image[0] != 0xE9:
        raise SystemExit("not an ESP application image")
    chip = struct.unpack_from("<H", image, 12)[0]
    magic, = struct.unpack_from("<I", image, DESCRIPTOR)
    project = image[DESCRIPTOR + 48:DESCRIPTOR + 80].split(b"\0")[0]
    if magic != APP_MAGIC or project != b"openosc_companion":
        raise SystemExit("not the companion application (the unmerged app .bin, not Recovery or a merged image)")
    version = image[DESCRIPTOR + 16:DESCRIPTOR + 48].split(b"\0")[0]
    packer = zlib.compressobj(9, zlib.DEFLATED, -15)  # Raw deflate: the module's ROM inflater reads it.
    packed = packer.compress(image) + packer.flush()
    header = struct.pack("<IHHIII32s12x", MAGIC, chip, 0, len(image), len(packed), zlib.crc32(packed), version)
    assert len(header) == 64
    assert zlib.decompress(packed, -15) == image
    return header + packed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("application", help="the module application .bin (for example esp32c3-addon-app-vX.bin)")
    parser.add_argument("-o", "--output", default="WIRELESS.OSM")
    args = parser.parse_args()
    with open(args.application, "rb") as f:
        image = f.read()
    data = pack(image)
    with open(args.output, "wb") as f:
        f.write(data)
    print(f"{args.output}: {len(image)} bytes packed to {len(data)}")


if __name__ == "__main__":
    main()
