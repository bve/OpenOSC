# Firmware engineering review

Reviewed the public OpenOSC tree at `3a500ab` (version 0.22.10) on 2026-11-30. The ZT706S application is the primary target. Its generator uses a serial module, while the ZT703S has a DAC/PWM output. Both share the scope, much of the multimeter, the storage stack and the update formats. The measurements below compare a build of that commit with the reviewed changes, using the same pinned compilers and release flags.

## Coverage and upstream context

| Area | Review and verification |
| --- | --- |
| Acquisition, DSP, calibration, instrument control and generator | Examined capture and interrupt handoff, FFT peak selection, timer divider selection, board capabilities and use of DMA-visible memory. Built both board configurations. Checked timer planning against a full prescaler search. |
| DMM, protocol decode, presentation, settings and localization | Traced packet decoding through the model-specific range tables, history, column reductions and UI. Ran the native and screen suites. The added ZT706S environment exercises its own packet, range and package rules in CI. |
| Platform, startup, display and power | Reviewed clock setup, watchdog servicing, the main and recovery loops, volatile register access, linker sections and stack reservations. Compared linked images and memory banks. |
| Storage, logging, USB/SCPI and recovery | Followed cache ownership, writeback, image validation, resource and program CRCs, USB session reset and main-loop dispatch. Checked both recovery images and the packaged applications. |
| ESP32-C3 companion | Built the public application and web recovery with ESP-IDF. Examined file requests, UART replies, portal shutdown and update-slot handling. The optional panel variant requires a separate private bundle. |
| Build tools, configuration and dependencies | Reviewed PlatformIO, the release workflow, board generation, translations and packaging. Ran Cppcheck 2.22 over the project and vendor source trees, then with the ZT706S application, recovery and ESP32-C3 compilation databases. Generated fonts, SDK macros and linker symbols limit the standalone analyzer's coverage. Vendor review covered integration, compilation and static scanning. |

Upstream work on transient DMM readings changes which packets contribute to statistics. The history changes here concern storage and display of readings after acceptance. High-frequency acquisition remains an open hardware validation item. [DMM pull request 151](https://github.com/bve/OpenOSC/pull/151) · [Scope validation issue 190](https://github.com/bve/OpenOSC/issues/190)

## Corrections and tradeoffs

- **Scope cache.** The 15,416-byte column cache previously had an initialized flash copy because its empty viewport contained a nonzero field. An optional viewport expresses whether the cache has a key. The linker now places the entire cache in DTCM `.bss`. On the ZT706S its size is still 15,416 bytes.
- **FFT.** The Blackman window starts its peak search at bin three. The old expression formed a pointer three positions past the beginning of a two-element array before subtracting one. The revised expression forms the valid end iterator directly.
- **DMM trend.** The absolute slot number now follows the 64-bit instrument clock. The redraw computes the visible ring window once and reuses it for both passes over the 240 columns. Tests cover the previous 32-bit boundary, ring expiry, HOLD marks and changing span.
- **Generator timing.** The search now considers a prescaler whose ideal reload falls just beyond the 16-bit register. It stops after exchanging the two divisor factors can only repeat or worsen candidates. In a host benchmark of 300 fractional requests at a 200 MHz timer clock, the median of three runs fell from 3.00 s to 0.019 s with the same checksum of selected registers. The benchmark used GCC 13.3 with `-Os` and requests from 5.0113 to 8.39 Hz.
- **C runtime heap.** Both STM32 images now use linker-defined allocation bounds. Newlib reports `ENOMEM` when a request would pass the end of SRAM4 in the application or enter the reserved 96 KiB stack in recovery. Failed requests preserve the previous break. LVGL continues to use its separate 60 KiB arena.
- **Storage and updates.** A read entirely within a dirty erase block uses its newer RAM contents. Host writes replacing a full 4 KiB block skip the preliminary read used to preserve untouched bytes. NOR verification still runs. Legacy image validation skips the second streaming CRC used only by bundled images.
- **Companion file transfer.** The HTTP worker now waits for a UART reply, portal shutdown or the existing timeout on a static semaphore. This removes the 10 ms polling wakeup while a request is pending. The companion application spends 80 additional bytes of static RAM on the change.

The STM32 firmware and host targets select C++23 for C++ translation units with the existing Arm GCC 12.3 toolchain on device. C dependencies retain their own language mode. The companion's ESP-IDF build already selects GNU C++23. The STM32 builds keep size optimization, LTO, disabled exceptions and disabled RTTI.

The JSF AV C++ review used Rev C as advisory guidance. Rules 203 and 204 informed the arithmetic and volatile side-effect changes. Rules 206 and 208 informed the allocation and exception review. OpenOSC uses placement construction in fixed memory, a bounded LVGL heap, compiler-specific sections, MMIO and assembly. Formal compliance would require a rule-by-rule assessment, documented deviations and target verification.

## Linked footprint

PlatformIO reports the following byte counts. Its STM32 RAM figure covers ordinary data and BSS. Dedicated banks and reserved stack require inspection of the ELF and linker script.

| Image | Flash before | Flash after | RAM before | RAM after |
| --- | ---: | ---: | ---: | ---: |
| ZT706S application | 1,348,480 | 1,333,520 | 79,524 | 79,524 |
| ZT703S application | 1,360,704 | 1,345,816 | 79,124 | 79,124 |
| Each STM32 recovery | 85,536 | 85,640 | 9,100 | 9,096 |
| ESP32-C3 companion | 1,251,350 | 1,251,404 | 51,212 | 51,292 |
| ESP32-C3 web recovery | 774,738 | 774,738 | 30,172 | 30,172 |

On ZT706S the linker leaves 50,264 bytes between the end of BSS and the stack top. This is a reservation, and live stack depth still needs device measurement. AXI sections reach 1,048,480 bytes into the 1 MiB bank, leaving **96 bytes**. The AHB record bank uses its full 128 KiB. In SRAM4, 1,856 bytes remain between the application's C heap start and its enforced limit. The firmware passes the existing section and stack assertions. [Application linker script](../ld/application.ld)

## Verification and open findings

The four STM32 images and both public ESP32-C3 images built. All seven release assets passed SHA-256 verification. All 130 native test cases and 39 Python tests passed. The screen suite passed under AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer in English, Chinese, Russian and Spanish. Board configuration, translations and localized font coverage passed their consistency checks. Additional host harnesses exercised NOR cache ownership and failed flush retries, mailbox replies, stale responses, timeout and shutdown, and heap growth and shrinkage at both bounds and at the extremes of `ptrdiff_t`.

- **USB command loss remains open.** A CDC DTR transition can rearm a ready OUT buffer, and session synchronization resets the parser. That provides a code path consistent with the reported lost mode command. A transport fix needs to preserve completed commands and isolate partial commands and replies across sessions. The upstream reproduction used a ZT703S. [USB issue 177](https://github.com/bve/OpenOSC/issues/177)
- **Bench validation is outstanding.** No handheld was available during this review. ZT706S trigger stability, generator output and acknowledgments, USB close/reopen behavior, installed-image boot, NOR power-loss behavior and battery current remain unmeasured. Host timings establish an algorithmic improvement. A power comparison needs the same clock profile, brightness, acquisition settings and companion state on the device.
