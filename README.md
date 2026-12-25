# OpenOSC<a href="https://github.com/bve/OpenOSC/releases"><img src="https://github.com/bve/OpenOSC/raw/refs/tags/download-badges/downloads-total.svg" alt="Total release downloads" align="absmiddle" hspace="8"></a>

<p align="center">
  <a href="https://trendoday.com/github/repo/bve/openosc"><picture>
    <source media="(max-width: 540px) and (prefers-color-scheme: dark)" srcset="https://trendoday.com/badge/github/repo/bve/openosc.svg?theme=dark" width="250">
    <source media="(max-width: 540px)" srcset="https://trendoday.com/badge/github/repo/bve/openosc.svg?theme=light" width="250">
    <source media="(prefers-color-scheme: dark)" srcset="https://trendoday.com/badge/github/repo/bve/openosc.svg?theme=dark">
    <img src="https://trendoday.com/badge/github/repo/bve/openosc.svg?theme=light" width="32%" alt="Trendoday Rising · Daily"></picture></a>
  <a href="https://upstar.dev/r/bve/OpenOSC"><picture>
    <source media="(max-width: 540px) and (prefers-color-scheme: dark)" srcset="https://upstar.dev/badge/bve/OpenOSC/rank-card-dark.svg" width="250">
    <source media="(max-width: 540px)" srcset="https://upstar.dev/badge/bve/OpenOSC/rank-card.svg" width="250">
    <source media="(prefers-color-scheme: dark)" srcset="https://upstar.dev/badge/bve/OpenOSC/rank-card-dark.svg">
    <img src="https://upstar.dev/badge/bve/OpenOSC/rank-card.svg" width="32%" alt="Upstar · This week in Embedded"></picture></a>
  <a href="https://upstar.dev/t/embedded/week/2026-11-23"><picture>
    <source media="(max-width: 540px) and (prefers-color-scheme: dark)" srcset="https://upstar.dev/badge/bve/OpenOSC/award/embedded-dark.svg" width="250">
    <source media="(max-width: 540px)" srcset="https://upstar.dev/badge/bve/OpenOSC/award/embedded.svg" width="250">
    <source media="(prefers-color-scheme: dark)" srcset="https://upstar.dev/badge/bve/OpenOSC/award/embedded-dark.svg">
    <img src="https://upstar.dev/badge/bve/OpenOSC/award/embedded.svg" width="32%" alt="Upstar · #3 Riser of the Week in Embedded, November 23–29, 2026"></picture></a>
</p>

Open-source firmware for the **ZT703S** and **ZT706S** handheld oscilloscope multimeters.

[**Install OpenOSC**](https://github.com/bve/OpenOSC/wiki/Installation) · [Stable release](https://github.com/bve/OpenOSC/releases/latest) · [Pre-releases](https://github.com/bve/OpenOSC/releases) · [User guide](https://github.com/bve/OpenOSC/wiki) · [Discussions](https://github.com/bve/OpenOSC/discussions)

<a name="screenshots"></a>
<a href="https://github.com/bve/OpenOSC/wiki/Screenshot-Gallery"><img src=".github/images/scope.png" width="32%" alt="Two-channel oscilloscope"></a>
<a href="https://github.com/bve/OpenOSC/wiki/Screenshot-Gallery#multimeter"><img src=".github/images/multimeter-charge.png" width="32%" alt="Multimeter with charge counter"></a>
<a href="https://github.com/bve/OpenOSC/wiki/Screenshot-Gallery#signal-generator"><img src=".github/images/generator.png" width="32%" alt="Signal generator"></a>

[View the screenshot gallery](https://github.com/bve/OpenOSC/wiki/Screenshot-Gallery) · [Controls](https://github.com/bve/OpenOSC/wiki/Controls) · [Menu map](https://github.com/bve/OpenOSC/wiki/Menu-Map) · [Ko-fi blog](https://ko-fi.com/val23/posts) · [Support the project](#support-the-project)

> [!WARNING]
> **OpenOSC is in active development.** You install the firmware at your own risk.
>
> The USB port shares ground with the measurement inputs. Read the [USB precautions](https://github.com/bve/OpenOSC/wiki/USB-and-Remote-Mode) before connecting a computer.

## Features

| Instrument | What you can do |
| --- | --- |
| [Oscilloscope](https://github.com/bve/OpenOSC/wiki/Oscilloscope) | Capture two channels with up to 512K points. Use [MATH](docs/SCOPE_MATH.md) to combine or filter signals. Explore Phosphor, FFT and waterfall views or run a [Bode sweep](https://github.com/bve/OpenOSC/wiki/Bode-Analyzer). |
| [Protocol decoders](https://github.com/bve/OpenOSC/wiki/Protocol-Decoders) | Inspect buses including UART, CAN FD, I²C, I3C, SMBus, SWD and cJTAG. Export events to CSV. |
| [Multimeter](https://github.com/bve/OpenOSC/wiki/Multimeter) | Measure temperature, charge, 4–20 mA loops and current with a [clamp](docs/DMM_CURRENT_CLAMP.md). [Check parts against limits](docs/DMM_QC_CHECK.md), record readings and review sessions on the device. |
| [Signal generator](https://github.com/bve/OpenOSC/wiki/Signal-Generator) | Generate standard waveforms, play a custom sample table or [clone a signal from Scope](docs/WAVEFORM_CLONE.md). |
| [Remote control](https://github.com/bve/OpenOSC/wiki/USB-and-Remote-Mode) | Use [SCPI](https://github.com/bve/OpenOSC/wiki/SCPI-Reference) and [client apps](https://github.com/bve/OpenOSC/wiki/Third-Party-Applications) over USB or an optional [ESP32-C3 or ESP32-S3](https://github.com/bve/OpenOSC/wiki/Mod-ESP32-C3-Wireless-Module). |

[Where settings moved](https://github.com/bve/OpenOSC/wiki/Menu-Map#moved-settings) · [Compare stable and pre-release features](https://github.com/bve/OpenOSC/wiki/Releases-and-Versioning)

**Oscilloscope**

- Two channels, up to 512K points, selectable performance profiles and CH1 interleave up to 280 MS/s (experimental on ZT703S)
- Auto Setup, Roll, zoom and pan, channel calibration, and edge, pulse-width, runt, rise/fall and video triggering
- Measurements, cursors, a hardware frequency counter, XY, MATH, FFT with a live [waterfall](docs/SCOPE_WATERFALL.md), reference traces, persistence and waveform density
- UART, RS-232, RS-485, DMX512, I²C, SPI, LIN, CAN, ISO CAN FD, 1-Wire, Modbus RTU, WS2812, IR (NEC, RC-5, RC-6), MDIO, SWD, MAVLink, SBUS, CRSF, DShot, DCF77, SDI-12 and SMBus decoding with CSV export
- Bode analysis with gain, phase and stability margins
- Compressed CSV and RAW waveform export and on-device file management

**Multimeter**

- AC/DC voltage and current, resistance, continuity, diode, capacitance and thermocouple temperature
- Auto and manual ranging, REL, four HOLD modes, statistics, trend chart, bar graph and analog dial
- High-voltage warning: a sign and a reading color from adjustable DC and AC thresholds
- Optional continuity flash: with **Settings > Display > DMM: continuity** set to Beep + flash, the screen turns yellow with black text for continuity
- [4-20 mA current loop](docs/DMM_CURRENT_LOOP.md): span percentage or engineering units, presets, square-root flow and NAMUR NE43 fault states
- On-device CSV session logging and ampere-hour counting

**Signal generator**

- Six built-in waveforms, adjustable square-wave duty cycle and [arbitrary waveform playback](docs/AWG.md)
- Background output in Scope and DMM with configurable startup behavior

**USB and remote control**

- USBTMC and USB CDC with SCPI, live remote control and firmware updates in the 200/100 performance profile
- Selectable USB controller modes with automatic activation
- Rigol DS and OWON XDM1041 command profiles and [desktop SCPI extensions](docs/SCPI_DESKTOP.md)
- Web and desktop clients from contributors. [OpenOSC Panel](https://github.com/Fyfar/openosc-panel) · [zoyi_gui](https://github.com/fletto2/zoyi_gui)
- Wi-Fi and Bluetooth LE SCPI with the optional [ESP32-C3 or ESP32-S3 companion for ZT703S](src/esp32/README.md)
- Wireless Module power and Wi-Fi mode restored at startup, a status bar Wi-Fi indicator and
  automatic clock sync. [Startup and status bar](src/esp32/README.md#startup-and-status-bar)

**Interface and files**

- English, German, Simplified Chinese, Russian, Spanish, Ukrainian, French, Slovak, Italian, Korean, Dutch, Polish and Persian, with customizable layouts, color schemes and high-contrast menus
- PNG screenshots with a built-in viewer and editable JSON settings
- Device uptime, wake on measurement, hold-to-power-off and watchdog restart

**Recovery bootloader**

- USB mass storage, firmware installation and package verification
- FAT check, repair and format, calibration viewer and factory-block backup
- Automatic startup when the main firmware is missing or invalid

On a 16 MiB SPI NOR, **FORMAT EXTERNAL DISK** in Recovery creates a 14 MiB FAT volume compatible
with the factory bootloader. OpenOSC uses a rotating journal outside that volume to recover an
interrupted 4 KiB rewrite before mounting the disk. Update both OpenOSC Recovery and firmware before
formatting. Installing an update preserves the existing volume. Formatting erases files and user
calibration, so export the data you want to keep first. To reformat a protected volume, use Recovery.
The factory bootloader writes directly to FAT. Safe eject still flushes the computer's writes and
lets it finish file operations that span several blocks.
When the factory boot recreates its directories before a root-directory replay, OpenOSC keeps
the first copy and gives the extra copies `OSCRxxxx.DIR` names while preserving their data.

## How it works

The device's own factory bootloader occupies the first 128 KiB of internal Flash. OpenOSC never
modifies it. OpenOSC is installed on top of it in two parts:

| Part | Address | Purpose |
| --- | --- | --- |
| Factory bootloader | `0x08000000` | Untouched, together with the calibration and factory settings stored in the same block. Accepts the stock `.ZTK` update containers. |
| OpenOSC Recovery | `0x08020000` | Second-stage bootloader (128 KiB). Exposes a USB drive and installs the main firmware. |
| OpenOSC firmware | `0x08040400` | The main application. |

## Custom startup image

Use Python with Pillow 9.1 or later to convert a PNG or JPEG to `BOOT.RGB`.

```sh
python3 scripts/make_boot_splash.py my-image.png
```

The converter fits the image to the 320 × 240 display and fills any margins with black. Copy
`BOOT.RGB` to the `/openosc` directory on the instrument's Recovery USB disk, safely eject it, and
start OpenOSC. The built-in splash appears while the disk starts. OpenOSC replaces it once it has
read the RGB565 pixels and verified the file. It keeps the built-in splash if the file is missing,
unreadable, or invalid. Remove
`/openosc/BOOT.RGB` to restore the built-in splash on every startup.

## Installation

<a name="how-it-works"></a>
<a name="step-1-install-the-recovery-bootloader-standard-update"></a>
<a name="optional-back-up-the-factory-block"></a>
<a name="step-2-install-the-openosc-firmware-through-recovery"></a>

- **First install** — Follow the [two-step guide](https://github.com/bve/OpenOSC/wiki/Installation) for your model. Install Recovery (`.ZTK`) through the factory updater, then the application (`.OSC`) through Recovery. The [factory block backup](https://github.com/bve/OpenOSC/wiki/Installation#optional-back-up-the-boot-block) is optional.
- **Already running OpenOSC** — See [Updating](https://github.com/bve/OpenOSC/wiki/Updating). Choose the standalone English `.OSC` or extract your model and [language](https://github.com/bve/OpenOSC/wiki/Updating#choose-a-language) from the localized ZIP.

<a name="going-back-to-the-stock-firmware"></a>

OpenOSC keeps the factory bootloader and factory calibration intact. [Return to stock firmware](https://github.com/bve/OpenOSC/wiki/Installation#going-back-to-the-stock-firmware) · [Troubleshooting](https://github.com/bve/OpenOSC/wiki/Troubleshooting)

<a name="copying-screenshots"></a>
<a name="custom-startup-image"></a>

[Copy screenshots](https://github.com/bve/OpenOSC/wiki/Screenshots-and-Captures) · [Customize the startup image](https://github.com/bve/OpenOSC/wiki/Files-on-the-Device#custom-startup-image) · [Settings](https://github.com/bve/OpenOSC/wiki/Settings-Menu)

## Building

Run `pio run` from the repository root with [PlatformIO](https://platformio.org/). See [Building](https://github.com/bve/OpenOSC/wiki/Building) for targets and outputs, [Translating](docs/TRANSLATING.md) for languages and [Architecture](https://github.com/bve/OpenOSC/wiki/Architecture-Overview) for the source layout.

## Contributing

[Report a bug](https://github.com/bve/OpenOSC/issues/new/choose) · [Contribution guide](CONTRIBUTING.md) · [Code of Conduct](CODE_OF_CONDUCT.md) · [Security policy](SECURITY.md)

<a name="releases"></a>
<a name="retro-gaming"></a>
<a name="other-devices"></a>

[FAQ and other devices](https://github.com/bve/OpenOSC/wiki/FAQ) · [OpenOSC-RetroGo](https://github.com/bve/OpenOSC-RetroGo)

## Support the project

If OpenOSC is useful to you, you can [support its development](https://github.com/bve/OpenOSC/wiki/Support-the-project) with a donation.

- [Ko-fi](https://ko-fi.com/val23)
- [Liberapay](https://liberapay.com/Val23)

## License

<a name="third-party-components"></a>

[GNU GPL v3.0](LICENSE). [Third-party components](https://github.com/bve/OpenOSC/wiki/Building#third-party-components) retain their own licenses. Product names and trademarks belong to their respective owners. OpenOSC is independent of the device manufacturer.
