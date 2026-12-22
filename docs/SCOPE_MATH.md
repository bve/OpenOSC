# Advanced MATH

Made by Nikonist. The MATH trace (Analyze > Display > MATH) adds operations on top of CH1 + CH2 and CH1 − CH2.

## Operations

| MATH | What it shows | Unit |
|---|---|---|
| CH1+CH2, CH1−CH2 | The sum or difference, as before. | V |
| CH1×CH2 | The product, point by point (for example voltage × a current probe's voltage). | V² |
| CH1÷CH2 | The ratio, point by point. Where CH2 is within half a code of zero, the trace leaves the screen. | none |
| Integral | The input's area from the left edge of the screen (zero there). | V·s |
| Derivative | The input's slope, taken across one column of the screen, so its noise follows the zoom. | V/s |
| Low-pass | A second-order Butterworth low-pass filter at the **Cutoff**. Removes noise above it. | V |
| High-pass | The same, high-pass: removes DC and slow drift below the cutoff. | V |
| Notch 50 Hz, Notch 60 Hz | Removes mains hum: the 50 or 60 Hz part and its 2nd and 3rd harmonics, fitted on the screen and subtracted. | V |
| Average | The mean of **Points** points centred on each point (a moving average): smooths without delay. | V |

The one-input operations (Integral to Average) work on the **Input** chosen on the page, CH1 or CH2; only that
channel has to be on. The page shows only the rows the operation uses: **Input**, **Cutoff** (10 Hz to 1 MHz,
the filters), **Points** (2 to 1024, the average), then **MATH coupling** (DC or AC: the visible mean removed).

## Scale

The filters, the notch and the average keep their input's volts: the MATH V/div steps as before. The product,
the ratio, the integral and the derivative have units of their own: the scale is a 1-2-5 step of that unit
chosen to fit, and the scale keys (MATH selected) step its gain. The card shows the unit (V², V/s, V·s).

## Messages on the plot

* **MATH: cutoff above half the sample rate**: the filter cannot work at this rate. Choose a lower cutoff or a
  shorter time/div.
* **MATH: needs one mains period on screen**: the notch fits the hum on what the screen shows; it needs 20 ms
  (50 Hz) or 16.7 ms (60 Hz). Lengthen the time/div.
* **MATH N/A**: an input is off (both for CH1 with CH2, the chosen one otherwise), or the two inputs cannot be
  combined (as before).

## Limits

* Like an analog filter, the low-pass and high-pass delay the signal a little (most near the cutoff). The
  average and the notch do not.
* The filters start before the screen's left edge (up to eight time constants, within the record) so the trace
  is settled when it appears; at the very start of a record they may still settle.
* The derivative of an 8-bit record is noisy at short time/div; zoom out, or low-pass first (not chained: one
  operation at a time).
* The integral starts at zero on the left edge of the screen: panning moves its start.
* The 50/60 Hz notch assumes the mains frequency is exact; a few tenths of a hertz off leaves a little hum.

## For developers

* `include/openosc/ui/scope/options.hpp`: `Math` (12 operations), `MathFilter` (cutoffs, points). Their two
  settings are in the padding before `panPpb` (`Options::mathInput`, `mathFilter`): `Options` stays 104 bytes, so
  the theme slots in SRAM4 and the preferences keep their size. JSON: `"math"` names, `"math_filter": {"input",
  "cutoff_hz", "points"}` written only when not the defaults.
* `src/ui/scope/source.cpp`: `Source::prepareMath` (once per projection: warm-up, divisors, the notch's least-squares
  fit on at most 65536 points) and `Source::mathAt` (stateless for ×, ÷ and d/dt; a state stepped forward for the
  others, with the last 8 outputs kept for interpolation). `projection.cpp` reads MATH sample by sample with it.
  No new static RAM: the state lives in the projection's `Source`.
* Tests: `test/test_math_advanced` (units, ramps, filters' pass and stop bands, notch, average, inputs) and
  `test/ui_screens` (`scope-math-*`, `display-math-*`). SCPI: `DISP:CONT MATHINPUT | MATHCUTOFF | MATHPOINTS`.
