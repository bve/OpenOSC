#!/usr/bin/env python3
"""Flash a Wireless Module USB image without erasing saved settings.

The merged USB image pads the NVS partition with 0xFF. Writing that file at
offset zero erases Wi-Fi credentials and the other module settings. This writes
every other byte of the same file and leaves NVS in place. Otadata is still
written, so the new application stays selected.
"""

import argparse
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_firmware as fw


def main():
    chips = {target.key: target for target in fw.ESP_TARGETS}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chip", required=True, choices=sorted(chips),
                        help="esp32c3, esp32s3 or esp32c5. Must match the USB image.")
    parser.add_argument("--port", help="Serial port of the module in ROM download mode")
    parser.add_argument("--dry-run", action="store_true", help="Print the write ranges and do not call esptool")
    parser.add_argument("--esptool", default="esptool.py", help="esptool executable (default: esptool.py)")
    parser.add_argument("image", type=Path, help="Merged OpenOSC-Companion-*-USB.bin")
    options = parser.parse_args()
    if not options.dry_run and not options.port:
        parser.error("--port is required unless --dry-run is set")
    target = chips[options.chip]
    image_path = options.image
    if not image_path.is_file():
        parser.error(f"No such image: {image_path}")
    try:
        segments = fw.preserved_flash_segments(image_path.read_bytes(), fw.partitions(target))
    except ValueError as error:
        parser.error(str(error))
    nvs_at, nvs_size = fw.partitions(target)["nvs"]
    print(f"Keeping NVS at 0x{nvs_at:x} size 0x{nvs_size:x} ({image_path})")
    for offset, data in segments:
        print(f"  write 0x{offset:x}  {len(data)} bytes")
    if options.dry_run:
        return
    with TemporaryDirectory(prefix="openosc-flash-") as directory:
        root = Path(directory)
        command = [options.esptool, "--chip", options.chip, "--port", options.port, "write_flash"]
        for offset, data in segments:
            path = root / f"segment-{offset:x}.bin"
            path.write_bytes(data)
            command.extend([hex(offset), str(path)])
        subprocess.run(command, check=True)


if __name__ == "__main__":
    main()
