"""Point the ESP32-C5 build at the RISC-V toolchain.

espressif32 6.13.0 installs and selects that toolchain only for the ESP32-C3 and ESP32-C6.
The ESP32-C5 is RISC-V as well. Its board manifest keeps the chip id and the bootloader
offset at 0x2000. This runs before the platform builder and teaches those scripts the C5.
"""

from pathlib import Path

Import("env")  # noqa: F821  # pylint: disable=undefined-variable

env = env  # noqa: F821
if env.BoardConfig().get("build.mcu") != "esp32c5":
    raise SystemExit("esp32c5_toolchain.py is only for the ESP32-C5 environments")

OLD = '("esp32c3", "esp32c6")'
NEW = '("esp32c3", "esp32c5", "esp32c6")'
root = Path(env.PioPlatform().get_dir())
for name in (
    "builder/main.py",
    "builder/frameworks/espidf.py",
    "builder/frameworks/ulp.py",
    "builder/frameworks/_embed_files.py",
    "platform.py",
):
    path = root / name
    if not path.is_file():
        continue
    text = path.read_text(encoding="utf-8")
    if OLD not in text:
        continue
    path.write_text(text.replace(OLD, NEW), encoding="utf-8")
