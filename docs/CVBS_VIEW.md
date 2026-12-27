# CVBS picture view

**Analyze → Display → View → CVBS** shows a 256 × 144 diagnostic picture from
CH1. It supports greyscale, PAL and NTSC-M colour, and reports basic signal
timing. The waveform views, Eye and Video Trigger remain separate features.

## Setup and controls

Connect composite video to CH1. The initial implementation needs CH1 alone
and **Record memory = 512K points**. On entering CVBS, choose **Use recommended
settings**, **Keep current settings**, or **Cancel**. The recommendation also
selects a 1X probe, 500 mV/div, 500 µs/div and CH1 as the trigger source.
Match the probe setting to the actual connection. The recommendation leaves
coupling, vertical offset, trigger type and trigger mode unchanged.

The decoder finds sync in the captured record; it does not require a hardware
Video Trigger. Auto trigger can provide records even without a trigger event.
Normal or Single mode still needs a suitable hardware trigger to acquire a
record. At the tested 12.5 MS/s, 512K points cover about 42 ms, enough for two
consecutive field boundaries and a complete field between them.

- **F3** cycles **Fast → Off → HQ → Fast**. Fast is the startup default. Off
  displays greyscale; colour identification still runs. HQ uses a longer filter.
  An asterisk means colour was requested but the picture fell back to greyscale.
- A short press of the **power/REL button** cycles the normal readout area.
  CVBS supplies its own signal readouts instead of the selected Measurements.
- **HOLD** freezes the capture and picture. F4 remains **Analyze / CVBS**.
- The view saves through the normal plot/theme settings and returns after
  normal power-off and restart. Colour quality is a session choice. Older
  firmware loads these plot settings as Y-T.

The readouts show PAL/NTSC when supported burst evidence identifies the colour
system, lock status, horizontal frequency and approximate vertical frequency
(`V~`). The other page shows the 625/50 or 525/60 timing family and **Interlaced**
when multiple records agree. The 525/60 label includes nominal 59.94 Hz signals.
Timing family alone does not identify colour encoding. Missing evidence is
reported as unknown; an absent burst does not prove the source is monochrome.
Loss of usable sync shows **CVBS: waiting for field**.

## Tested scope and current limits

PAL greyscale/colour, source loss/reconnection, Off/HQ/Fast, view switching and
saved-view restart have been exercised on a ZT703S with a live 625/50 CCTV camera.
NTSC-M currently has synthetic host-side coverage, not a physical-source test.
The picture below is a camera view of a hand-held printed Test Card F, not a
calibrated video generator. Its frame-rate reading is illustrative.

![ZT703S displaying a PAL camera view of a printed Test Card F](../.github/images/cvbs-test-card.png)

SECAM, PAL-M/N/60, NTSC 4.43, explicit 240p/288p support and deinterlacing are
not implemented. NTSC colour currently assumes NTSC-M's 7.5 IRE black setup.
Brightness/contrast/hue controls and calibrated video-level measurements are
also future work. Other scope models and a wider range of real sources need
testing. The initial acquisition settings intentionally constrain sample rate
and record duration; arbitrary timebases or two-channel captures may not decode.

## Implementation and host checks

The decoder uses `FrameView` for corrected samples in linear, banked and wrapped
captures. Its bounded sync scan, line selection and PAL/NTSC colour path use
existing plot storage and two transient FFT scratch buffers; CVBS, FFT and Eye
are mutually exclusive projections. Ordinary measurement jobs are suspended in
CVBS. No full-resolution video frame is allocated separately.

The 1 KiB level-acquisition histogram resides in the plot's AXI workspace and
is cleared before use; it has no flash initializer. The steady-state sync and
picture loops are unchanged by that placement, preserving the 48 KiB DTCM stack
reserve on current main.

The normal builds disable `OPENOSC_CVBS_PROFILE`. Defining it as 1 enables the
optional stage timings. The decoder tests generate pulse schedules and picture
patterns locally, including partial vertical sync, burst failures and capture
layout cases. They need no camera recording.

```sh
pio test -e native -f test_cvbs_poc -f test_video_trigger -f test_footer_pages
pio test -e native_ui -f test_ui_plot_scale
python3 scripts/i18n.py check
python3 scripts/test_ui_screens.py
```
