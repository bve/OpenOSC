// Device facts for ZT703S / ZT706S on OpenOSC 0.21.x, from the SCPI reference + measurements on a
// real ZT703S. Pickers use these lists
// because the firmware rejects off-step V/div (-222) — never offer free entry for them.
import { t } from './i18n';
import { dmmRangeText, dmmValueText, fmtHz, type DmmFormat } from './format';
import { tcRange, type TcType } from './thermocouple';

export type Mode = 'dmm' | 'scope' | 'gen' | 'bode';
export type Profile = 'DS1052' | 'XDM1041';

// The second row of an instrument: views over the same profile and loop, so switching them never changes
// the profile. The first is the default; an instrument with one has no row.
export const WORKSPACES = {
  dmm: [{ id: 'live', label: 'Live' }, { id: 'test', label: 'Test' }],
  scope: [{ id: 'trace', label: 'Trace' }, { id: 'decoder', label: 'Decoder' }],
  gen: [{ id: 'output', label: 'Output' }],
  bode: [{ id: 'sweep', label: 'Sweep' }],
} as const satisfies Record<Mode, readonly { id: string; label: string }[]>;
export type Workspace = (typeof WORKSPACES)[Mode][number]['id'];
export const shownWorkspace = <T extends string>(list: readonly { id: T }[], saved: string | undefined): T =>
  list.find((w) => w.id === saved)?.id ?? list[0].id;

// Generator keeps whatever profile is active (no re-enumeration); Bode needs scope capture.
export const PROFILE_OF: Record<Mode, Profile | null> = {
  dmm: 'XDM1041',
  scope: 'DS1052',
  gen: null,
  bode: 'DS1052',
};

export const SWITCH_MS = 760; // measured scope⇄DMM SYST:MODE → *IDN? answered
export const RECONNECT_MS = 5000; // how long a reconnect waits for the device; it returns in ~SWITCH_MS

export type LinkKind = 'usb' | 'wifi' | 'ble';
export const LINK_LABEL: Record<LinkKind, string> = { usb: 'USB', wifi: 'Wi-Fi', ble: 'Bluetooth' };
// SYST:WIRE:RSSI? (0.23 level): `wifi,ble,apClients`, dBm or NAN. The level of the link in use, null without one.
export function rssiOf(reply: string, kind: LinkKind): number | null {
  const dbm = parseFloat(reply.split(',')[kind === 'ble' ? 1 : 0]); // not Number: '' would read 0 dBm
  return Number.isFinite(dbm) && dbm <= 0 && dbm > -128 ? dbm : null;
}
// As the meter's Wireless Module menu shows it (firmware companion/signal_levels.hpp signalQuality).
export const signalQuality = (dbm: number) => (dbm >= -60 ? 'Good' : dbm >= -75 ? 'Fair' : 'Weak');
export const signalText = (dbm: number) => {
  const q = signalQuality(dbm);
  return t('{dbm} dBm ({quality})', { dbm, quality: q === 'Good' ? t('Good') : q === 'Fair' ? t('Fair') : t('Weak') });
};

// The panel's own warning, not the meter's grading: at the 2026-12-04 bench -76…-80 dBm ran clean at 16.5 dBm
// TX while -85 dBm failed, so the meter's Weak alone would warn on a working link. A slow or lost poll counts
// too: RSSI is the router → module side only, and the weak side there was module → router.
const SIGNAL_RISKY_DBM = -81, SIGNAL_STALL_MS = 1000, SIGNAL_CLEAR_POLLS = 2;
// good: consecutive good polls. hidden: the user hid this episode's warning; a new episode shows again.
export type Signal = { dbm: number | null; warn: boolean; hidden: boolean; good: number };
export const SIGNAL_NONE: Signal = { dbm: null, warn: false, hidden: false, good: 0 };
// One poll: its level (null: none) and its time on the wire (Infinity: no reply).
export function nextSignal(s: Signal, dbm: number | null, ms: number): Signal {
  const stalled = !(ms <= SIGNAL_STALL_MS);
  const level = stalled && dbm === null ? s.dbm : dbm; // a lost poll keeps the last level
  if (stalled || (dbm !== null && dbm <= SIGNAL_RISKY_DBM)) return { dbm: level, warn: true, hidden: s.warn && s.hidden, good: 0 };
  const good = s.good + 1, warn = s.warn && good < SIGNAL_CLEAR_POLLS;
  return { dbm: level, warn, hidden: warn && s.hidden, good };
}

// The warning while it shows, with the remedy that fits the link (TX power is a Wi-Fi setting); null otherwise.
export function signalWarning(s: Signal, kind: LinkKind): string | null {
  if (!s.warn || s.hidden || kind === 'usb') return null;
  const fix = kind === 'wifi'
    ? t('Move the meter closer to the router, or raise Wi-Fi TX power on the meter (Settings → Wireless Module).')
    : t('Move the meter closer to this computer.');
  return s.dbm === null
    ? t('{link} link unstable: the panel may freeze or drop. {fix}', { link: LINK_LABEL[kind], fix })
    : t('{link} link unstable ({dbm} dBm): the panel may freeze or drop. {fix}', { link: LINK_LABEL[kind], dbm: s.dbm, fix });
}

// The module's WebSocket answers 409 until TCP keepalive drops a half-open client: idle 15 s + 3 × 5 s
// (OpenOSC src/esp32c3/main/scpi_websocket.cpp).
export const reconnectMs = (kind: LinkKind) => (kind === 'wifi' ? 35_000 : RECONNECT_MS);

export const TIMEBASES = [
  10e-9, 25e-9, 50e-9, 100e-9, 250e-9, 500e-9,
  1e-6, 2e-6, 5e-6, 10e-6, 20e-6, 50e-6, 100e-6, 200e-6, 500e-6,
  1e-3, 2e-3, 5e-3, 10e-3, 20e-3, 50e-3, 100e-3, 200e-3, 500e-3,
  1, 2, 5, 10, 20,
];
// The meter's X-Y caps the timebase at 100 ms/div (firmware trace_move.hpp MaximumTimebaseNs: Roll starts above).
export const XY_TB_MAX = TIMEBASES.indexOf(100e-3);

// mV/div at the input, before probe ratio.
export const VDIV_MV = [20, 40, 50, 100, 200, 500, 1000, 2000, 2500, 5000, 10000];
// Probe ratios the firmware takes (CHANn:PROB); 20 and 200 from the 0.22 level (acquisition/probe_attenuation.hpp).
const PROBES = [1, 10, 50, 100, 500, 1000, 10000];
const PROBES_V022 = [1, 10, 20, 50, 100, 200, 500, 1000, 10000];
export const probesFor = (fw: string | undefined) => (fwHas(fw, 'v022') ? PROBES_V022 : PROBES);
export const MEM_DEPTHS = [65536, 131072, 262144, 524288];

export type Shape = 'SIN' | 'SQU' | 'TRI' | 'HALF' | 'POS' | 'RAMP';
export const SHAPES: { id: Shape; label: string }[] = [
  { id: 'SIN', label: 'Sine' },
  { id: 'SQU', label: 'Square' },
  { id: 'TRI', label: 'Triangle' },
  { id: 'HALF', label: 'Half sine' },
  { id: 'POS', label: 'Positive sine' },
  { id: 'RAMP', label: 'Ramp' },
];

// Scope trigger types (TRIG:MODE, firmware docs/SCOPE_TRIGGERS.md); all but Edge need FW.qualTrig.
// VID (Video, 0.22.11) is a state the meter can report, never offered: its settings (standard, sync, line)
// are set on the meter only.
export type TrigType = 'EDGE' | 'PULS' | 'RUNT' | 'SLOP' | 'VID';
export const TRIG_TYPES: { id: Exclude<TrigType, 'VID'>; label: string }[] = [
  { id: 'EDGE', label: 'Edge' },
  { id: 'PULS', label: 'Pulse' },
  { id: 'RUNT', label: 'Runt' },
  { id: 'SLOP', label: 'Rise/fall' },
];
// What TRIG:MODE? may answer: the offered types plus Video.
export const TRIG_READ_TYPES: TrigType[] = [...TRIG_TYPES.map((x) => x.id), 'VID'];
// TRIG:WHEN. Any is offered for Runt only; the firmware also accepts it for Pulse (measured 0.21.19).
export type TrigWhen = 'ANY' | 'LESS' | 'GRE' | 'INS' | 'OUTS';
// Runt and Rise/fall trigger on a band (TRIG:LEV:LOW/HIGH), the others on TRIG:EDGE:LEV.
export const isBand = (x: TrigType) => x === 'RUNT' || x === 'SLOP';
export const TRIG_TIME = { min: 1e-9, max: 1 }; // TRIG:TIME:LOW/UPP, seconds (TriggerSettings)
// The band level a Runt or Rise/fall trigger decides on (firmware docs/SCOPE_TRIGGERS.md): a positive runt
// its low, a negative one its high; a rise its high, a fall its low.
export const decidesHigh = (x: { type: TrigType; slope: 'POS' | 'NEG' }) => (x.type === 'SLOP') === (x.slope === 'POS');

// Per-model limits, from OpenOSC 0.21.7 source (generator/waveform.hpp, generator/capabilities.hpp,
// module_wave.cpp, acquisition/interleave.hpp) and the wiki's Supported Devices / Signal Generator.
// Both boards share scope timebases, V/div steps, DMM functions and the SCPI dialects; DMM ranges
// and resolution come from the device itself. ZT706S values are the firmware's nominal ones:
// upstream marks that board "not yet run on hardware".
export type Model = 'ZT703S' | 'ZT706S';
// SYST:CAP? (0.23 level): `KEY=value` fields, MODEL the board. null: no MODEL, or one this panel doesn't know.
export function capsModel(reply: string): Model | null {
  const model = reply.split(',').find((f) => f.startsWith('MODEL='))?.slice('MODEL='.length).trim();
  return model === 'ZT703S' || model === 'ZT706S' ? model : null;
}
export const MODELS: Record<Model, {
  maxHz: Record<Shape, number>;
  minHz: number;
  duty: { min: number; max: number; step: number };
  levels: boolean; // ZT703S: DAC level profiles / codes / square drive
  amplitude: boolean; // ZT706S: SOUR:VOLT, 0.1 V steps
  counts: number;
}> = {
  ZT703S: {
    // Sine at exactly 344 kHz is rejected on hardware, so the UI ceiling sits just below.
    maxHz: { SIN: 343_999, SQU: 1_000_000, TRI: 100_000, HALF: 129_000, POS: 294_000, RAMP: 100_000 },
    minHz: 0.001,
    duty: { min: 0, max: 100, step: 0.5 },
    levels: true, amplitude: false, counts: 25000,
  },
  ZT706S: {
    maxHz: { SIN: 10_000_000, SQU: 2_000_000, TRI: 2_000_000, HALF: 2_000_000, POS: 2_000_000, RAMP: 200_000 },
    minHz: 1,
    duty: { min: 1, max: 100, step: 0.1 },
    levels: false, amplitude: true, counts: 66000,
  },
};

// "0.21.9" ≥ "0.21.8"; an unknown version counts as old.
export function fwAtLeast(fw: string | undefined, min: string): boolean {
  const a = (fw ?? '').match(/\d+/g)?.map(Number) ?? [], b = min.split('.').map(Number);
  for (let i = 0; i < b.length; i++) if ((a[i] ?? -1) !== b[i]) return (a[i] ?? -1) > b[i];
  return true;
}
// The oldest firmware the panel supports and the first firmware of each gated feature.
// desktop: WAV:FRAM?, WAV:POIN:MODE PEAK, WAV:MEAS?, MMEM (firmware docs/SCPI_DESKTOP.md).
// dacCap: a limit, not a feature (genMaxHz). qualTrig: TRIG:MODE PULS/RUNT/SLOP and their settings.
// v022: everything 0.22 adds that the panel sends or formats differently (grouped ACQ:STAT?/ACQ:SETT?,
// probes 20/200, SYST:DMM:TEMP:TYPE, per-value R/C prefix). One level, not one gate per pre-release:
// 0.22.0-0.22.11 count as 0.21. Values only newer firmware reports (VID, CNT?) need no gate.
// v023: SYST:CAP? (0.23.3), SYST:WIRE:RSSI? (0.23.5), SYST:DMM:CONT? WARN* (0.23.7); 0.23.0-0.23.6 count as 0.22.
export const FW = { min: '0.21.4', dacCap: '0.21.8', desktop: '0.21.9', qualTrig: '0.21.19', v022: '0.22.12', v023: '0.23.7' } as const;
type FwFeature = keyof typeof FW;
// Below the minimum or unreadable: no gated feature at all.
export const fwHas = (fw: string | undefined, f: FwFeature) => fwAtLeast(fw, FW.min) && fwAtLeast(fw, FW[f]);

// ZT703S from 0.21.8: on the 200 MHz profile (the only one with USB) a DAC update takes ≥ 32 timer
// ticks, so a DAC shape plays at most 200 MHz / 32 / 28 points = 223.2 kHz (waveform.hpp
// SlowProfileTimerTicks, maximumMillihertz). Older firmware keeps the measured 0.21.4/0.21.5 limits.
const ZT703S_DAC_MAX = 223_214;
export function genMaxHz(model: Model, fw: string | undefined): Record<Shape, number> {
  const m = MODELS[model].maxHz;
  if (model !== 'ZT703S' || !fwHas(fw, 'dacCap')) return m;
  return { ...m, SIN: Math.min(m.SIN, ZT703S_DAC_MAX), POS: Math.min(m.POS, ZT703S_DAC_MAX) };
}

// ACQ:INT:STAT? blocker bits: why a requested interleave is not in force.
// Names follow InterleaveConditions::Blocker (acquisition/interleave.hpp).
const INTERLEAVE_BLOCKERS: [number, string][] = [
  [1, 'board'], [2, 'performance profile'], [4, 'timebase'], [8, 'not CH1 alone'], [16, 'Roll'],
  [32, 'internal capture'], [64, 'generator DAC'], [128, 'option off'],
];
export const interleaveBlockers = (bits: number) => INTERLEAVE_BLOCKERS.filter(([b]) => bits & b).map(([, name]) => name);

// ZT706S module: highest amplitude (V) for a shape at a frequency (module_wave.cpp limitMillivolts).
export function ampLimit(shape: Shape, hz: number): number {
  if (shape === 'SIN') return hz < 1e6 ? 5 : hz < 7e6 ? 4 : hz < 10e6 ? 3.5 : 3;
  if (shape === 'TRI' || shape === 'HALF' || shape === 'POS') return hz < 1e6 ? 5 : 4;
  return shape === 'RAMP' ? 4 : 5;
}

// ZT706S: the highest sine the module plays at an amplitude (capabilities.hpp sineMaximumMillihertz).
const sineMaxAt = (volts: number) => (volts <= 3 ? 10e6 : volts <= 3.5 ? 9.52e6 : volts <= 4 ? 6.9e6 : 995e3);

// ZT703S: the generator's DAC stream shares the bus with the capture, so the scope's maximum sample
// rate is halved while it runs (firmware bus_load.cpp). A Dedicated square on PWM (drive PWM, or from
// 1 kHz: waveform.hpp Levels::pwm) and the ZT706S module (UART) don't load the bus.
export function genHalvesScope(model: Model, g: { out: boolean; shape: Shape; prof: string; drive: string; freq: number }): boolean {
  const pwm = g.shape === 'SQU' && g.prof === 'DED' && (g.drive === 'PWM' || g.freq >= 1000);
  return model === 'ZT703S' && g.out && !pwm;
}
export const HALVED_NOTE = 'Generator on: scope max sample rate is halved while it runs (the DAC shares the bus with the capture).';

// Top of a Bode sweep: the sine limit, on the ZT706S also capped by the amplitude set.
export const bodeMaxHz = (model: Model, volts: number, fw: string | undefined) =>
  Math.min(genMaxHz(model, fw).SIN, MODELS[model].amplitude ? sineMaxAt(volts) : Infinity);

// A Bode point's timebase: at least 4 periods on the 10 divisions.
export const bodeTimebase = (f: number) => TIMEBASES.find((tb) => tb * 10 >= 4 / f) ?? TIMEBASES.at(-1)!;

// Estimated sweep time (s), fitted on a ZT703S (0.21.14): per point the settle plus 3 records
// (r = 10 × the timebase at 32 768 per channel), each arriving every 2r below 1 s and r + ~1.2 s above,
// at least ~0.5 s of commands and transfer; the ZT706S module adds ~0.6 s per command.
// Wi-Fi / Bluetooth (2048-sample points, ZT703S 0.22.20): records about one apart, 2.5 records + 0.2 s after
// the settle (1 Hz 17.9 s, 13 Hz 1.7, ≥ 80 Hz 0.2–0.4; a 1 s record, 4 Hz, took 6.7 s: the meter's 1 s wait).
export const bodeEta = (plan: number[], model: Model, via: LinkKind = 'usb') => plan.reduce((s, f) => {
  const r = 10 * bodeTimebase(f), settle = Math.max(0.08, 5 / f);
  const point = via === 'usb' ? Math.max(0.5, settle + 3 * (r + Math.min(r, 1.2))) : settle + 2.5 * r + 0.2;
  return s + point + (model === 'ZT706S' ? 0.6 : 0);
}, 0);

// The Bode view shows a "slow signal" line on these points (they take ~3.5–24 s). Rounded like the
// SOUR:FREQ that pointCmds sends: bodePlan's 10 Hz point is 10.000000000000002.
export const bodeSlow = (f: number) => +f.toPrecision(6) <= 10;

// A sweep's range, stop already capped at the sine ceiling. 1 Hz is the lowest preset (~20 s a
// point). Stop at least 1 % over Start: narrow enough to zoom on a resonance (a 40 kHz transducer),
// wide enough that the points aren't one frequency. Null when valid.
const BODE_MIN_HZ = 1;
export const BODE_STARTS = [1, 10, 100, 1000]; // preset Start (Hz)
export const BODE_PPD = [5, 10, 20, 50]; // preset points per decade
export const BODE_COUNTS = [25, 50, 100, 200]; // Custom: points in the range
const BODE_MIN_SPAN = 1.01;
export function bodeRangeError(start: number, stop: number): string | null {
  if (start < BODE_MIN_HZ) return t("Start can't go below {min}.", { min: fmtHz(BODE_MIN_HZ) });
  if (start >= stop) return t('Start ({start}) must be below Stop ({stop}).', { start: fmtHz(start), stop: fmtHz(stop) });
  if (stop < BODE_MIN_SPAN * start) return t('Stop must be at least 1 % above Start: {min} or more.', { min: fmtHz(BODE_MIN_SPAN * start) });
  return null;
}

// Log-spaced frequencies, n ≥ 2, both ends included.
const logSpace = (start: number, stop: number, n: number) =>
  Array.from({ length: n }, (_, i) => start * (stop / start) ** (i / (n - 1)));

// Sweep frequencies at `ppd` points a decade (the presets).
export const bodePlan = (start: number, stop: number, ppd: number) =>
  logSpace(start, stop, Math.max(2, Math.round(Math.log10(stop / start) * ppd) + 1));

// The sweep a setting runs, shared by the Bode preview and the sweep; Stop capped at the sine ceiling.
// Custom spreads a total count over its range, as network analysers do: points a decade would leave
// a narrow span nearly empty (38–76 kHz at 50 a decade is 16 points).
export function bodeSweepPlan(b: { start: number; stop: number; custom: boolean; ppd: number; count: number }, max: number) {
  const stop = Math.min(b.stop, max);
  return b.custom ? logSpace(b.start, stop, b.count) : bodePlan(b.start, stop, b.ppd);
}

export type DmmFunc =
  | 'VDC' | 'VAC' | 'MVDC' | 'MVAC' | 'ADC' | 'AAC' | 'MADC' | 'MAAC'
  | 'RES' | 'CONT' | 'DIOD' | 'CAP' | 'TEMP';

// Ranges come from the device (SYST:DMM:RANG:LIST?). `dp`: a function it lists none for shows one
// layout, base unit and that many decimals (measured on the ZT703S; diode also OpenOSC dmm/scale.hpp).
const DMM_FUNCS: { id: DmmFunc; label: string; short: string; base: string; dp?: number }[] = [
  { id: 'VDC', label: 'DC Voltage', short: 'V⎓', base: 'V' },
  { id: 'VAC', label: 'AC Voltage', short: 'V~', base: 'V' },
  { id: 'MVDC', label: 'DC Millivolts', short: 'mV⎓', base: 'V' },
  { id: 'MVAC', label: 'AC Millivolts', short: 'mV~', base: 'V' },
  { id: 'ADC', label: 'DC Current', short: 'A⎓', base: 'A' },
  { id: 'AAC', label: 'AC Current', short: 'A~', base: 'A' },
  { id: 'MADC', label: 'DC Milliamps', short: 'mA⎓', base: 'A' },
  { id: 'MAAC', label: 'AC Milliamps', short: 'mA~', base: 'A' },
  { id: 'RES', label: 'Resistance', short: 'Ω', base: 'Ω' },
  { id: 'CONT', label: 'Continuity', short: '•))', base: 'Ω', dp: 2 },
  { id: 'DIOD', label: 'Diode', short: '→|', base: 'V', dp: 3 },
  { id: 'CAP', label: 'Capacitance', short: '⊣⊢', base: 'F' },
  { id: 'TEMP', label: 'Temperature', short: '°C', base: '°C', dp: 1 },
];
export const funcInfo = (id: DmmFunc) => DMM_FUNCS.find((x) => x.id === id)!;

export const HOLD_MODES = ['MAN', 'DEL', 'STAB', 'AUTO'] as const;
export type HoldMode = (typeof HOLD_MODES)[number];

// A channel's volts per division at the probe tip.
export const vdiv = (c: { vdivMv: number; probe: number }) => (c.vdivMv * c.probe) / 1000;

// Hazardous live voltage (common touch limits: 60 V DC, 30 V AC rms). OL on the top V range is above
// 1000 V. The firmware warns about neither (upstream #42).
// The meter's Voltage warning (0.23 level, SYST:DMM:CONT? WARNING/WARNDC/WARNAC, whole volts 10–250).
export type VoltWarn = { on: boolean; dc: number; ac: number };
const FIXED: VoltWarn = { on: true, dc: 60, ac: 30 };
const KIND = { VDC: ['dc', 'DC'], VAC: ['ac', 'AC rms'] } as const;

// `meter`: its settings (null below the 0.23 level or unread: FIXED). With them, as the meter does (firmware
// docs/SCPI_DESKTOP.md): on at the threshold, and a warning `showing` holds down to 95 % of it; FIXED is
// strictly above. OL on the top range warns even with the meter's warning off: over 1000 V is the panel's floor.
export function hazard(func: DmmFunc, v: number | null, over: boolean, topRange: boolean, meter: VoltWarn | null = null, showing = false): string | null {
  if (func !== 'VDC' && func !== 'VAC') return null;
  const w = meter ?? FIXED, [key, unit] = KIND[func], limit = w[key];
  const live = v !== null && !over && w.on && (meter ? Math.abs(v) >= (showing ? 0.95 : 1) * limit : Math.abs(v) > limit);
  return (over && topRange) || live ? t('Hazardous voltage: above {limit} V {unit}', { limit, unit }) : null;
}

const PREFIX: [number, string][] = [[1e6, 'M'], [1e3, 'k'], [1, ''], [1e-3, 'm'], [1e-6, 'µ'], [1e-9, 'n'], [1e-12, 'p']];
// 5 digits: matches the firmware's range decimals on both models (dmm/ranges.cpp: ZT703S 2.5 V → 4
// decimals, 25000 counts; ZT706S 6.6 V → 4 decimals, 66000 counts).
const DIGITS = 5;
// Ranges the meter shows with one decimal where the digit rule gives two (OpenOSC dmm/ranges.cpp):
// 750 V AC and the ZT703S's 250 MΩ.
const ONE_DECIMAL = [750, 250e6];

// A function as recordings, the CSV and messages name it; an app thermocouple type in brackets.
export const dmmLabel = (func: DmmFunc, tc?: TcType | null) => funcInfo(func).label + (tc ? ` (type ${tc})` : '');

// What the meter can read in a function, base unit (°F when set), for a typed trigger or chart value.
// Ranged functions: their top range (SYST:DMM:RANG:LIST?; null = not known, no limit), DC both signs.
// Diode 0…3.3 V (firmware DiodeScale), type K −270…1372 °C (TypeK), an app type its NIST span,
// continuity the display's counts at its two decimals. REL shows a difference: ± the whole span.
export function dmmLimits(func: DmmFunc, top: number | null, counts: number, tc: TcType | null, fahrenheit: boolean, rel: boolean): [number, number] {
  const [lo, hi] = dmmSpan(func, top ?? Infinity, counts, tc, fahrenheit);
  return rel ? [lo - hi, hi - lo] : [lo, hi];
}

function dmmSpan(func: DmmFunc, top: number, counts: number, tc: TcType | null, fahrenheit: boolean): [number, number] {
  if (func === 'TEMP') {
    const c = tc ? tcRange(tc) : [-270, 1372];
    return fahrenheit ? [c[0] * 1.8 + 32, c[1] * 1.8 + 32] : [c[0], c[1]];
  }
  if (func === 'DIOD') return [0, 3.3];
  if (func === 'CONT') return [0, counts / 100];
  return [func.endsWith('DC') ? -top : 0, top];
}

// A function's base unit; temperature follows the meter's °C/°F setting.
export const dmmBase = (func: DmmFunc, fahrenheit: boolean) => (fahrenheit && func === 'TEMP' ? '°F' : funcInfo(func).base);

// How a multimeter value reads: resistance and capacitance with each value's own prefix on the 0.22 level
// (#168), as the meter's screen shows them; everything else, and older firmware, with the range's.
export const dmmFormatter = (fw: string | undefined, func: DmmFunc | undefined): DmmFormat =>
  (func === 'RES' || func === 'CAP') && fwHas(fw, 'v022') ? dmmValueText : dmmRangeText;

// A reading's unit and decimals: the function's fixed layout, else its active range's.
export function dmmScale(func: DmmFunc, rangeMax?: number, fahrenheit = false) {
  const base = dmmBase(func, fahrenheit), { dp } = funcInfo(func);
  return dp === undefined ? scaleFor(rangeMax ?? 1, base) : { div: 1, unit: base, dp, lsd: 10 ** -dp };
}

// DMM display prefix and decimals from a range's maximum.
export function scaleFor(ref: number, base: string) {
  const r = Math.abs(ref) || 1;
  // The meter's 1000 V range is in V; its 999.9 nF and µF ranges stay in nF and µF (just under one).
  const [div, p] = PREFIX.find(([d]) => r / d >= 1 && !(r === 1000 && d > 1)) ?? PREFIX.at(-1)!;
  const digits = base === 'F' ? 4 : DIGITS; // capacitance ranges are 4-digit (9.999 nF … 99.99 mF) on both models
  const dp = ONE_DECIMAL.includes(r) ? 1 : Math.max(0, digits - 1 - Math.floor(Math.log10(r / div) + 1e-9));
  return { div, unit: p + base, dp, lsd: div * 10 ** -dp };
}

// ---- The meter's protocol decoder setup (DEC:*, from FW.v022). Source: OpenOSC src/scpi/decode_settings.cpp
// (same nodes 0.22.12 … 0.23.18) and docs/SCPI_DESKTOP.md → Protocol decoder setup. Keywords are the short
// forms the DEC:…? queries answer with; a refused value changes nothing at the meter.
type Opt = { id: string; label: string };
export type DecField = { label: string; path: string } & (
  | { kind: 'choice'; options: readonly Opt[]; def: string }
  | { kind: 'int' | 'volt' | 'time' | 'pct'; min: number; max: number; def: number }
);
const opts = (...ids: string[]): Opt[] => ids.map((id) => ({ id, label: id }));
const CHANS: Opt[] = [{ id: 'CHAN1', label: 'CH1' }, { id: 'CHAN2', label: 'CH2' }];
const ORDER: Opt[] = [{ id: 'LSBF', label: 'LSB first' }, { id: 'MSBF', label: 'MSB first' }];
const IDLE: Opt[] = [{ id: 'NORM', label: 'Idle high' }, { id: 'INV', label: 'Idle low' }];
const VOLT = (max: number, def: number, min = -max) => ({ kind: 'volt', min, max, def }) as const;
const BAUD = (def: number) => ({ kind: 'int', min: 50, max: 20_000_000, def }) as const;
export const DEC_FIELDS = {
  src: { label: 'Source', path: 'DEC:UART:SOUR', kind: 'choice', options: CHANS, def: 'CHAN1' }, // LIN:SOUR is the same field
  baud: { label: 'Baud', path: 'DEC:UART:BAUD', ...BAUD(115_200) },
  bits: { label: 'Data bits', path: 'DEC:UART:BITS', kind: 'choice', options: opts('5', '6', '7', '8', '9'), def: '8' },
  par: { label: 'Parity', path: 'DEC:UART:PAR', kind: 'choice', options: [{ id: 'NONE', label: 'None' }, { id: 'EVEN', label: 'Even' }, { id: 'ODD', label: 'Odd' }, { id: 'MARK', label: 'Mark' }, { id: 'SPAC', label: 'Space' }], def: 'NONE' },
  stop: { label: 'Stop bits', path: 'DEC:UART:STOP', kind: 'choice', options: opts('1', '1.5', '2'), def: '1' },
  order: { label: 'Bit order', path: 'DEC:UART:BITO', kind: 'choice', options: ORDER, def: 'LSBF' },
  pol: { label: 'Polarity', path: 'DEC:UART:POL', kind: 'choice', options: IDLE, def: 'NORM' },
  rs232Thr: { label: 'Threshold', path: 'DEC:RS232:THR', ...VOLT(25, 0) },
  rs485Src: { label: 'Source', path: 'DEC:RS485:SOUR', kind: 'choice', options: [{ id: 'DIFF', label: 'CH1 − CH2' }, { id: 'CHAN1', label: 'RO on CH1' }, { id: 'CHAN2', label: 'RO on CH2' }], def: 'DIFF' },
  rs485Pol: { label: 'Polarity', path: 'DEC:RS485:POL', kind: 'choice', options: IDLE, def: 'NORM' },
  rs485Thr: { label: 'Threshold CH1 − CH2', path: 'DEC:RS485:THR', ...VOLT(400, 0) },
  i2cSda: { label: 'SDA', path: 'DEC:I2C:SDA', kind: 'choice', options: CHANS, def: 'CHAN1' },
  spiSclk: { label: 'Clock', path: 'DEC:SPI:SCLK', kind: 'choice', options: CHANS, def: 'CHAN2' },
  spiMode: { label: 'Mode', path: 'DEC:SPI:MODE', kind: 'choice', options: opts('0', '1', '2', '3'), def: '0' },
  spiBits: { label: 'Bits a word', path: 'DEC:SPI:BITS', kind: 'choice', options: opts(...Array.from({ length: 13 }, (_, i) => String(i + 4))), def: '8' },
  spiOrder: { label: 'Bit order', path: 'DEC:SPI:BITO', kind: 'choice', options: ORDER, def: 'MSBF' },
  spiWord: { label: 'Word starts', path: 'DEC:SPI:WORD', kind: 'choice', options: [{ id: 'PAUS', label: 'After a pause' }, { id: 'MAN', label: 'At a point' }], def: 'PAUS' },
  spiPause: { label: 'Pause', path: 'DEC:SPI:PAUS', kind: 'time', min: 1e-9, max: 0.1, def: 10e-6 },
  spiPoint: { label: 'First word at point', path: 'DEC:SPI:POIN', kind: 'int', min: 0, max: 2_147_483_647, def: 0 },
  linBaud: { label: 'Baud', path: 'DEC:LIN:BAUD', ...BAUD(19_200) },
  linChk: { label: 'Checksum', path: 'DEC:LIN:CHEC', kind: 'choice', options: [{ id: 'CLAS', label: 'Classic' }, { id: 'ENH', label: 'Enhanced' }], def: 'ENH' },
  canSrc: { label: 'Source', path: 'DEC:CAN:SOUR', kind: 'choice', options: [{ id: 'CHAN1', label: 'RXD on CH1' }, { id: 'CHAN2', label: 'RXD on CH2' }, { id: 'DIFF', label: 'CANH − CANL' }], def: 'CHAN1' },
  canRate: { label: 'Bit rate', path: 'DEC:CAN:BITR', kind: 'int', min: 5000, max: 1_000_000, def: 500_000 },
  canSamp: { label: 'Sample point %', path: 'DEC:CAN:SAMP', kind: 'pct', min: 10, max: 90, def: 75 },
  fdRate: { label: 'FD data rate', path: 'DEC:CAN:FD:BITR', kind: 'int', min: 5000, max: 10_000_000, def: 2_000_000 },
  fdSamp: { label: 'FD sample point %', path: 'DEC:CAN:FD:SAMP', kind: 'pct', min: 10, max: 90, def: 75 },
  canThr: { label: 'Threshold CANH − CANL', path: 'DEC:CAN:THR', ...VOLT(400, 0.7) },
  thr1: { label: 'CH1 threshold', path: 'DEC:THR:CHAN1', ...VOLT(400, 1.65) },
  thr2: { label: 'CH2 threshold', path: 'DEC:THR:CHAN2', ...VOLT(400, 1.65) },
  hystMode: { label: 'Hysteresis', path: 'DEC:HYST:MODE', kind: 'choice', options: [{ id: 'AUTO', label: 'Auto' }, { id: 'MAN', label: 'Manual' }], def: 'AUTO' },
  hyst: { label: 'Hysteresis band', path: 'DEC:HYST', ...VOLT(100, 0.2, 0) },
} as const satisfies Record<string, DecField>;
export type DecKey = keyof typeof DEC_FIELDS;
type DecValues = Record<DecKey, string | number>; // a choice's keyword, else the value in V, s, % or baud
export type DecSetup = { prot: string } & DecValues; // prot: DEC:PROT? (the protocol while on, else OFF)
export const DEC_DEFAULTS = Object.fromEntries(Object.entries(DEC_FIELDS).map(([k, f]) => [k, f.def])) as DecValues;

// `lines`: the single-ended inputs it decodes, whose thresholds (DEC:THR:CHANn) apply: its source, both
// channels, or a source that may be differential (CH1 − CH2 uses the protocol's own threshold). RS-232 has its own.
type DecProtocol = { id: string; label: string; fw: 'v022' | 'v023'; lines: 'src' | 'both' | 'rs485' | 'can' | 'none'; fields: readonly DecKey[]; labels?: Partial<Record<DecKey, string>> };
const SERIAL: DecKey[] = ['baud', 'bits', 'par', 'stop', 'order'];
const RS485: DecKey[] = ['rs485Src', 'rs485Pol', 'rs485Thr'];
// ponytail: LIN's per-ID frame length (DEC:LIN:LENG, 64 IDs, default unknown) is left to the meter's menu.
export const DEC_PROTOCOLS: readonly DecProtocol[] = [
  { id: 'UART', label: 'UART', fw: 'v022', lines: 'src', fields: ['src', ...SERIAL, 'pol'] },
  { id: 'I2C', label: 'I²C', fw: 'v022', lines: 'both', fields: ['i2cSda'] },
  { id: 'SPI', label: 'SPI', fw: 'v022', lines: 'both', fields: ['spiSclk', 'spiMode', 'spiBits', 'spiOrder', 'spiWord', 'spiPause', 'spiPoint'] },
  { id: 'LIN', label: 'LIN', fw: 'v022', lines: 'src', fields: ['src', 'linBaud', 'linChk'] },
  { id: 'CAN', label: 'CAN / CAN FD', fw: 'v022', lines: 'can', fields: ['canSrc', 'canRate', 'canSamp', 'fdRate', 'fdSamp', 'canThr'] }, // CANFD is an alias: never sent
  { id: 'RS232', label: 'RS-232', fw: 'v022', lines: 'none', fields: ['src', ...SERIAL, 'rs232Thr'] },
  { id: 'RS485', label: 'RS-485 / 422', fw: 'v022', lines: 'rs485', fields: [...RS485, ...SERIAL] },
  { id: 'DMX512', label: 'DMX512', fw: 'v022', lines: 'rs485', fields: RS485 },
  { id: 'ONEWIRE', label: '1-Wire', fw: 'v023', lines: 'src', fields: ['src'] },
  { id: 'MODBUS', label: 'Modbus RTU', fw: 'v023', lines: 'rs485', fields: [...RS485, 'baud', 'par', 'stop'] },
  { id: 'WS2812', label: 'WS2812', fw: 'v023', lines: 'src', fields: ['src'] },
  { id: 'IR', label: 'IR (NEC)', fw: 'v023', lines: 'src', fields: ['src'] },
  { id: 'MDIO', label: 'MDIO', fw: 'v023', lines: 'both', fields: ['src'], labels: { src: 'MDC' } },
];
export const decProtocols = (fw: string | undefined) => DEC_PROTOCOLS.filter((p) => fwHas(fw, p.fw));
export const decProtocol = (id: string) => DEC_PROTOCOLS.find((p) => p.id === id);

export const decReadFields = (p: DecProtocol): DecKey[] => [...p.fields, 'thr1', 'thr2', 'hystMode', 'hyst'];

// The settings in force for this protocol and these values, in form order (a field another one switches
// off, such as SPI's pause in point mode, is left out).
export function decFields(prot: string, v: DecValues): DecKey[] {
  const p = decProtocol(prot);
  if (!p) return [];
  const chan = (src: string | number) => (src === 'CHAN1' ? ['thr1' as const] : src === 'CHAN2' ? ['thr2' as const] : []);
  const lines = { src: chan(v.src), both: ['thr1', 'thr2'] as const, rs485: chan(v.rs485Src), can: chan(v.canSrc), none: [] }[p.lines];
  const off: Partial<Record<DecKey, boolean>> = {
    rs485Thr: v.rs485Src !== 'DIFF', canThr: v.canSrc !== 'DIFF', spiPause: v.spiWord !== 'PAUS', spiPoint: v.spiWord !== 'MAN',
  };
  return [...p.fields.filter((k) => !off[k]), ...lines, 'hystMode', ...(v.hystMode === 'MAN' ? ['hyst' as const] : [])];
}

const DEC_STEP = { int: 1, volt: 1e-3, time: 1e-9, pct: 0.1 };
const DEC_UNIT = { int: '', volt: ' V', time: ' s', pct: ' %' };
// Why the meter would refuse this value (-222 range/step, -221 the CAN FD rate below the nominal), else null.
export function decRefusal(k: DecKey, v: number, cur: DecValues): string | null {
  const f: DecField = DEC_FIELDS[k];
  if (f.kind === 'choice') return null;
  if (!Number.isFinite(v) || v < f.min || v > f.max) return t('{label}: {min} to {max}', { label: t(f.label), min: `${f.min}${DEC_UNIT[f.kind]}`, max: `${f.max}${DEC_UNIT[f.kind]}` });
  const steps = v / DEC_STEP[f.kind];
  if (Math.abs(steps - Math.round(steps)) > 1e-6 * Math.max(1, Math.abs(steps))) return t('{label}: in steps of {step}', { label: t(f.label), step: `${DEC_STEP[f.kind]}${DEC_UNIT[f.kind]}` });
  if (k === 'fdRate' && v < +cur.canRate) return t("The FD data rate can't be below the bit rate ({rate})", { rate: cur.canRate });
  if (k === 'canRate' && v > +cur.fdRate) return t("The bit rate can't be above the FD data rate ({rate}): raise that first", { rate: cur.fdRate });
  return null;
}

// The SCPI argument: a keyword as is, numbers on the field's step (time in ns, an exact integer).
export function decArg(k: DecKey, v: string | number): string {
  const f: DecField = DEC_FIELDS[k];
  if (f.kind === 'choice') return String(v);
  return f.kind === 'time' ? `${Math.round(+v * 1e9)}NS` : f.kind === 'int' ? String(Math.round(+v)) : (+v).toFixed(f.kind === 'volt' ? 3 : 1);
}

// A DEC:…? reply as the field's value; undefined when it isn't one (NAN, an unknown keyword).
export function decValue(k: DecKey, reply: string): string | number | undefined {
  const f: DecField = DEC_FIELDS[k];
  if (f.kind === 'choice') return f.options.find((o) => o.id === reply.trim().toUpperCase())?.id;
  const v = parseFloat(reply);
  return Number.isFinite(v) ? v : undefined;
}
