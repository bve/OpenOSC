# DMM 4-20 mA current loop

The current-loop mode reads a 4-20 mA (or 0-20 mA) process signal on the mA DC range and shows where it
sits in its span: as a percentage, or as the engineering value the transmitter stands for (°F, psi, CFM,
kW and so on). It is a view of the mA DC reading. The meter measures exactly as in mA DC, on the
**COM** and **mA** jacks.

## Selecting the mode

With the meter on its current input, press **F4** until the function sign shows **4-20mA** (**0-20mA**
with the 0-20 mA input span). The order is mA DC, mA AC, then the loop. The mode is saved like any other function and comes back after a restart.

## The screen

| Large digits | Under the digits | When |
| --- | --- | --- |
| `12.000 mA` | `50.0%`, or `72.5 °F` with the span's percentage on the right | **Large digits: mA** (default) |
| `72.5 °F` | `12.000 mA` | **Large digits: Scaled** |

A state tag follows the secondary value when the current is outside the span:

| Tag | Current (4-20 mA span) | Meaning |
| --- | --- | --- |
| `OPEN` | below 1.0 mA | No current, for example a broken wire, a blown fuse or no loop supply. `OPEN` shows alone, without a value or percentage (under the mA digits, or in the large digits with mA underneath when **Large digits** is **Scaled**). |
| `LOW` | 1.0 to 4 mA | Below the span, for example zero drift. With NAMUR NE43 on, `LOW` covers 3.6 to 4 mA. |
| `HIGH` | above 20 mA | Above the span. With NAMUR NE43 on, `HIGH` covers 20 to 21 mA. |
| `FAULT LO` | 1.0 to 3.6 mA | NAMUR NE43 only: the transmitter signals a fault. |
| `FAULT HI` | 21.0 mA and above | NAMUR NE43 only: the transmitter signals a fault. |

MIN, MAX and AVG are always in mA. With **Large digits: Scaled** they take their unit from the mA line
above them. The meter's own overload still shows `OL`, separately from these tags. The bar graph and the analog
dial show the span from 0 to 100 %, following the transfer function.

## Settings

Open **MENU → Measurement → 4-20 mA loop**. Each change is saved at once.

| Row | Choices | What it does |
| --- | --- | --- |
| **Preset** | Custom, 0..100%, 0..60 Hz, 0..2000 ppm, 0..100%RH, 32..212 °F, -40..100 °C, 0..5 "WC, 0..100 psi, 0..16 bar, 0..1000 A, 0..500 kW | Sets **4 mA value**, **20 mA value**, **Unit** and **Resolution** in one step. Every value can still be changed afterwards. An edit makes the row show **Custom**. |
| **4 mA value** | -100000 to 100000 | The value at the bottom of the span (4 mA, or 0 mA with a 0-20 mA input). Left/Right change the last digit. Up/Down change it by 1, or by 100 in whole units. |
| **20 mA value** | -100000 to 100000 | The value at 20 mA. A **4 mA value** above the **20 mA value** maps an inverse (20-4 mA) loop. |
| **Unit** | Auto, %, °F, °C, psi, bar, Pa, kPa, "WC, CFM, GPM, ppm, %RH, Hz, A, kW | The unit after the value. **Auto** shows `%` for 0..100 and no unit otherwise. |
| **Resolution** | 0.1, 1 | One decimal, or whole units for wide spans such as 0..20000 CFM. Choosing 1 rounds both values to whole units. |
| **Input span** | 4-20 mA, 0-20 mA | The current at the bottom of the span. |
| **Transfer** | Linear, Square root | **Square root** reads flow from a differential-pressure transmitter (orifice plate, venturi, pitot array): value = low + √(span fraction) × (high − low). The percentage on the right is the flow's too. Below the span the result is 0 % flow, and above it 100 %. |
| **NAMUR NE43** | Off, On | Shows `FAULT LO` and `FAULT HI`. Applies to a 4-20 mA span only. |
| **Large digits** | mA, Scaled | Which value the large digits show. |
| **Reset to 0-100%** | | Every row back to its default: 4-20 mA, linear, 0..100 %, NAMUR off, mA in the digits. |

The DMM menu row shows the span, for example `-40..100 °C`.

## CSV logging

**Measurement → Logging → CSV logging** (`DMMnnnnn.CSV`) has four extra columns:

| Column | Content |
| --- | --- |
| `loop_percent` | The percentage of the span after the transfer function (with **Square root**, the flow's), to 0.1 as on the screen. |
| `loop_value` | The mapped value at the **Resolution** setting (0.1 or whole units), as on the screen. |
| `loop_unit` | The unit, quoted, or empty. |
| `loop_state` | `in_span`, `low`, `high`, `open`, `fault_low`, `fault_high` or `overload`. |

The columns are filled while the 4-20 mA mode shows, and empty in every other function. With the loop
`open`, only `loop_state` is filled. `value_si` keeps
the current in amperes as before.

## Remote control

The same settings are available as `SYST:DMM:CONT` rows. See [SCPI_DESKTOP.md](SCPI_DESKTOP.md#multimeter-4-20-ma-current-loop).

## Hardware

Both the ZT703S and the ZT706S read 4-20 mA on their mA DC range. The mode has been tested on
hardware on both models, including a ZT703S with a Druck UPS III loop calibrator.
