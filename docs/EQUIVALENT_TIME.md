# Equivalent time

On a board that supports it, the Scope can show a repetitive signal at a finer time resolution than its
ADC samples. Choose **Settings → Device → Performance → Equivalent time → Auto**. The row is there only
on such a board; today that is the ZT-702S.

| Board | ADC | Equivalent time | Record |
| --- | --- | --- | --- |
| ZT-702S | 34.3 MS/s (29 ns a point) | 240 MS/s (4.17 ns a point) | 2048 points, 8.5 µs |

## What it does

An ADC takes one sample every sample period. A signal that repeats, and a trigger on it, give the same
piece of the signal again with every record, each time shifted by a fraction of a sample period, because
the signal and the ADC's clock are not locked to each other. The board measures that fraction for every
trigger with a hardware timer and puts the record's samples where they belong on a grid that fine. After
a few dozen triggers the grid is full: one record of the signal, as if sampled that many times faster.

The folded record takes the place of the plain ones. Everything reads it as any other record: the trace,
cursors, readouts, zoom and pan, the record map, saved waveforms, `WAV:DATA?`. The record map's caption
says **ET** and the folded record's own points, for example `ET 2K`.

## When it runs

Auto folds when all of this holds, and shows the plain records otherwise:

- the time base is fast enough for the folded record to cover the screen (500 ns/div and faster on the
  ZT-702S);
- the trigger is an Edge trigger, in Auto, Normal or Single;
- not Roll.

The row's value says which: `Auto, active`, or `Auto, waits:` and the first thing it waits for.

It also needs the signal: the plain records stay on screen until every point of the grid has a sample and
all phases came in recently. That takes a few dozen triggered records. A record the trigger was forced on,
or one Auto showed without a trigger, is not folded.

## What to keep in mind

- **Repetitive signals only.** Each point of the folded record comes from a different repetition. A
  signal that does not repeat (serial data, a single event, anything that changes from trigger to
  trigger) comes out as a mixture of its records. That is why the setting is off by default.
- A signal locked to the instrument's own clock at a ratio that lands every trigger on the same phase
  never fills the grid; the plain records stay.
- The points are the ADC's own samples, not averaged: noise shows as it is, on a finer grid. The analog
  bandwidth is unchanged; what goes away is the interpolation between few samples.
- A change of the time base's rate, the trigger's level, slope or position starts the fold over.
- ZT-702S: it folds at the three fastest sample rates (26.7 to 34.3 MS/s), which the time bases it runs at
  use. Where a record's samples go comes from one hardware count of the trigger's edge, not from the data, so
  other edges near the trigger's do no harm and the signal may be fast: an 8 MHz square folds, in Auto and
  in Normal. The edge of a logic output takes one or two points: there the grid is the limit, not the
  input.

## SCPI

| Command | |
| --- | --- |
| `ACQ:MODE RTIM\|ETIM` | Real time or equivalent time, as on the Rigol DS1000E. Saved like the menu's choice. `ETIM` on a board without it: error -241. |
| `ACQ:MODE?` | `RTIM` or `ETIM`: the choice, not whether it folds now. |
| `ACQ:ETIM:STAT?` | `<may fold>,<blockers>`: 1 and 0 while the request may fold; else the sum of 2 off, 4 time base, 8 Roll, 16 not an Edge trigger, 32 internal capture (1: the board has none). |

`WAV:PRE?` describes the record on show: an equivalent-time record has its own point count and its grid's
increment. `ACQ:SRAT?` and `ACQ:MDEP?` stay the ADC's rate and the plain record's depth.
