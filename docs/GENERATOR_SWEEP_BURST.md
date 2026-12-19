# Generator: preview, offset, sweep and burst (ZT703S)

The main screen has the frequency, four chips (wave, level or duty, amplitude, offset in volts) and the preview on a panel, drawn over the whole DAC range. Output settings are in four groups (Level, Sweep, Burst, Calibrate): Up and Down walk the rows and the group follows.

With the output off and no reference running, the output jack is held low. Left floating it picked up the scope's 20 kHz offset PWM.

These settings are on **Generator → Params (F3) → Output settings**. The sweep, burst and offset rows are for the ZT703S DAC. The ZT706S module has none of them.

## Preview

The generator screen shows three periods of the waveform, a faint centre line and faint marks between the periods. An Arbitrary waveform shows three, two or one periods, fewer the more detail the table has. A burst shows the whole burst with its idle part. A sweep shows a chirp of the waveform.

## Amplitude and offset

**Amplitude** is the span (maximum − minimum) and **Offset** its centre; **DAC minimum** and **DAC maximum** are the two ends. All four are in volts, in steps of 0.05 V. Changing any makes the level **Custom**.

The volts are the DAC codes scaled by **Full scale**, the voltage of code 4095 (2.54 V as shipped, measured with a scope on one unit). Nothing in the device is calibrated: measure the real output with the scope and enter the measured value in Full scale, and every row follows it.

## Sweep

| Row | Meaning |
| --- | --- |
| Sweep | Off, Linear or Log |
| Sweep start, Sweep stop | Whole Hz, 1-2-5 steps |
| Sweep time | One pass, 0.1 s to 10 min |
| Direction | Up, Down or Up-down |

One table plays for the whole sweep. Its points per cycle are those the highest frequency allows (at least 28), and the timer's update rate follows the frequency every 10 ms. The highest frequency is the same as for the DAC shape (a square on the DAC: 100 kHz). The big frequency readout shows the frequency playing now. A Dedicated square plays from the DAC (not PWM) while a sweep or burst is set.

## Burst

**Burst cycles** (0 is off) cycles of the waveform, then **Burst idle** idle cycles, repeated. Cycles and idle together are at most 36. The idle level is the middle for a sine and the low level for the other shapes. The table holds the whole burst, so the burst repeats every (cycles + idle) / frequency.

A sweep and a burst are not set together. Sweep, burst and Full scale are kept in the settings file. The Bode sweep ignores them.

## Folders in the AWG list

**Wave → AWG file** lists the folders inside `/openosc/AWG` too. A folder ends with `/`; MENU enters it, `../` goes up.


The list shows a small picture of the selected file's waveform and its number of points. The waveform loaded last (its path is in the settings file (`generator`, `awg_file`)) is read again at power-on, so Arbitrary is ready after a restart. A waveform received over SCPI is not kept.

## Arbitrary files: rate from the name, automatic selection

- A file named like `Sweep_8192Sps.csv` or `Sweep_8.192kSps.csv` (also `M` for mega) suggests that sample rate
  after loading; the instrument asks whether to use it or keep the current one. Other names behave as before.
- After a manual load the output is switched to Arbitrary without asking when it is off. If another waveform
  is running, the instrument asks first.
- The last loaded file is stored in the settings file (`generator`, `awg_file`).
- Calibration (Full scale) is limited to 1.00 .. 2.60 V; the default is 2.54 V, measured at code 4095.
- The built-in waveforms are previewed beside the Wave list while a shape is highlighted.
- The ZT706S shares these screens; sweep, burst and volt calibration are DAC-only (ZT703S).
