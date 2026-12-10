import { create } from 'zustand';
import { t } from './i18n';
import { DEC_DEFAULTS, fwHas, SIGNAL_NONE, WORKSPACES, XY_TB_MAX, type DecSetup, type DmmFunc, type HoldMode, type LinkKind, type Mode, type Model, type Profile, type Shape, type Signal, type TrigType, type VoltWarn, type TrigWhen, type Workspace } from './device';
import { emptyStats, MEAS_KEYS, type DmmStats, type FftSpan, type FftWindow, type MathOp } from './dsp';
import type { TcType } from './thermocouple';
import type { TestFunc, TestRef, TestRow } from './dmmtest';

// Colour themes; their colours are in index.css. The first is the default.
export const THEMES = [
  { id: 'dark', label: 'Dark', kind: 'dark' },
  { id: 'carbon', label: 'Carbon', kind: 'dark' },
  { id: 'datasheet', label: 'Datasheet', kind: 'light' },
  { id: 'frontpanel', label: 'Front Panel', kind: 'light' },
] as const;
export type Theme = (typeof THEMES)[number]['id'];
// 'system' (the default) follows the OS dark/light setting with Dark or Datasheet.
export type ThemeChoice = Theme | 'system';
export const initialTheme = (saved: string | null): ThemeChoice => THEMES.find((theme) => theme.id === saved)?.id ?? 'system';
export const resolveTheme = (choice: ThemeChoice, osDark: boolean): Theme =>
  choice !== 'system' ? choice : osDark ? 'dark' : 'datasheet';

// The meter's decoder (io/decoder.ts readDecoder): `on` its DEC:STAT?, `res` its DEC:RES? (null: no result),
// `table` the events of the last revision downloaded, `offAtMeter` the meter switched it off while shown.
// Replaced at most twice a second, never per frame.
export type DecRes = { status: string; protocol: string; events: number; lost: number; dropped: number; hash: string; revision: number };
// id: id_hex, '' when none; extra: the protocol's own non-empty columns (io/decoder.ts parseDecCsv).
export type DecEvent = { start: number; kind: string; id: string; hex: string; ascii: string; flags: string; extra: Record<string, string> };
export type DecTable = { revision: number; events: DecEvent[]; csv: string }; // csv: DEC:DATA? as sent (the CSV button)
export type Decoder = { on: boolean; res: DecRes | null; table: DecTable | null; offAtMeter: boolean };

type LinkState = 'disconnected' | 'connecting' | 'connected' | 'switching' | 'reconnecting';

export type Channel = { on: boolean; coup: 'DC' | 'AC'; probe: number; vdivMv: number; offsetDiv: number };
type Sweep = 'AUTO' | 'NORM' | 'SING';
// slope: also the qualified types' polarity (one firmware field). level: Edge and Pulse; lvLow/lvHigh:
// the Runt and Rise/fall band (volts); tLow/tUpp: time limits (seconds).
export type ScopeTrig = {
  type: TrigType; src: 1 | 2; slope: 'POS' | 'NEG'; level: number; nrej: boolean; pos: number;
  when: TrigWhen; tLow: number; tUpp: number; lvLow: number; lvHigh: number;
};
export const CURSOR_MODES = ['OFF', 'T', 'V', 'TV'] as const; // the device's Off / Time / Level / Time+Level
export type CursorMode = (typeof CURSOR_MODES)[number];
export const SCOPE_FOLDS = ['ch0', 'ch1', 'math', 'hor', 'trig', 'acq'] as const; // the Scope sidebar sections
export type ScopeFold = (typeof SCOPE_FOLDS)[number];
// The Scope readouts on show, `${ch}:${key}` (FC: the channel's hardware counter, not in WAV:MEAS?). Phase and
// delay are CH2 against CH1: CH2's only.
const PAIR_KEYS: readonly string[] = ['phase', 'delay'];
// 2: MATH, the browser's levels of its trace.
export const MEAS_PICKS = [
  ...([0, 1] as const).flatMap((ch) => ['fc', ...MEAS_KEYS].filter((k) => ch || !PAIR_KEYS.includes(k)).map((k) => `${ch}:${k}` as const)),
  ...(['vpp', 'mean', 'rms'] as const).map((k) => `2:${k}` as const),
];
export type MeasPick = (typeof MEAS_PICKS)[number];
export const MEAS_MAX = 8;
export const TREND_WINDOWS = [10, 60, 600, 3600, 0] as const; // DMM trend, seconds (0: all)
type TrendY = { key: string; lo: number; hi: number }; // `key`: the function and unit it was set in
export type XyStyle = 'dots' | 'lines';
export const FFT_SCALES = ['DBV', 'DBFS', 'LIN'] as const;
export type FftScale = (typeof FFT_SCALES)[number];
export type SaveOff = 'unavailable' | 'full' | 'other-tab' | 'failed'; // why the DMM recording isn't saved
export type Cond = { above: boolean; v: number }; // a logging trigger condition, `v` in the base unit
// The logging trigger (dmmlog.ts). `key`: the function and unit the conditions were entered in.
export type Trig = { key: string; start: Cond | null; stop: Cond | null; repeat: boolean };
export const NO_TRIG: Trig = { key: '', start: null, stop: null, repeat: false };

// Mirrors the device. io.ts writes device state here and turns user edits of the
// `dmm` / `scope` / `gen` settings into SCPI (diff-based, see io.ts sync()).
export type State = {
  link: LinkState;
  error: string | null;
  errors: number;
  idn: { model: string; serial: string; fw: string } | null;
  fwWarn: string | null; // firmware below FW.min or unreadable ('' then): connect waits for answerFw
  model: Model; // detected on connect (SOUR:VOLT? exists on ZT706S only)
  profile: Profile;
  via: LinkKind; // the link the session runs over (set when it opens)
  voltWarn: VoltWarn | null; // the meter's Voltage warning settings (0.23 level); null: the fixed ones; fresh per link
  signal: Signal; // the Wireless Module's level and the panel's warning (0.23 level, Wi-Fi/BLE); fresh per link
  par: boolean; // SYST:PAR on (0.22 level): the meter serves scope and DMM in this session, whatever `profile`
  mode: Mode;
  remote: boolean;
  console: boolean;
  consoleLog: string[];
  shot: boolean;
  // Who holds the link across UI events: the Files dialog or a Bode sweep (up to the end of its restore).
  // While set, no live loop runs and a mode switch or the other holder is refused.
  lease: null | 'files' | 'bode';
  stats: string;
  theme: Theme; // set through theme.ts, which also applies and saves it
  themeChoice: ThemeChoice; // what the picker shows; `theme` is what it resolves to
  // View-only flags: kept out of the dmm/scope slices so toggling them sends no SCPI. Some survive a
  // reload (prefs.ts).
  cursors: CursorMode;
  scopeFolds: ScopeFold[];
  scopeMeas: MeasPick[];
  workspace: Partial<Record<Mode, Workspace>>; // the second row per instrument (device.ts WORKSPACES); unset = its first
  // The Multimeter's Test workspace (written by dmmtest.ts only). `captured` only grows (the sound follows it);
  // `dropped`: rows lost to the cap; `phase`: the part between the probes now.
  test: { refs: Partial<Record<TestFunc, TestRef>>; rows: TestRow[]; captured: number; dropped: number; sound: boolean; phase: 'none' | 'settling' | 'stable' };
  trendWin: number;
  trendY: TrendY | null;
  fft: boolean;
  fftWin: FftWindow;
  fftScale: FftScale;
  fftSrc: 0 | 1;
  fftSpan: FftSpan;
  fftMarkers: boolean;
  decoder: Decoder | null; // null: not read yet on the Decoder workspace
  xy: boolean; // the scope plots CH2 against CH1 (the meter itself stays Y-T); off on every load
  xyStyle: XyStyle;
  // MATH trace (view-only, off on every load): CH1 op CH2 on its own scale (V/div, V²/div for MUL) and position.
  math: { op: 'OFF' | MathOp; scale: number; offsetDiv: number };
  // Record zoom (view-only, honoured only while stopped: io/scope.ts heldZoom): `len` samples from `start`
  // (fractional) of the held record `seq`, `samples` long. null: the normal screen window.
  zoom: { start: number; len: number; seq: number; samples: number } | null;
  bodeCursors: boolean;
  logging: boolean;
  armed: boolean; // waiting for `trig.start`; never while logging
  trig: Trig; // app-only: never in the `dmm` slice, which is diffed into SCPI
  update: boolean; // a newer deploy exists (src/pwa.ts); the user decides when to reload

  // tcType: the meter's thermocouple type on the 0.22 level (SYST:DMM:TEMP:TYPE), null = K; unused below it.
  dmm: { func: DmmFunc; auto: boolean; range: number; hold: boolean; holdMode: HoldMode; rel: boolean; cj: number | null; tcType: TcType | null };
  ranges: number[]; // SI maxima from SYST:DMM:RANG:LIST?
  fahrenheit: boolean; // SYST:DMM:TEMP:UNIT?
  // App-only: the thermocouple type the app converts DC mV as (null = none; type K is the meter's TEMP),
  // and its cold junction in °C (never sent: the meter's CJUN is for its own type K).
  tc: TcType | null;
  tcCj: number;
  // `func`/`tc`: what the meter measured it as (`RES?` field 0, the app type), which lags a click by the CONF.
  reading: { v: number | null; over: boolean; blank: boolean; sec: number | null; seq: number; func?: DmmFunc; tc?: TcType | null } | null;
  recRev: number; // moves on every change of the recording (dmmlog.ts `dmmRec`, kept out of the store)
  dstats: DmmStats; // of every recorded reading; `n` is the recording's count
  recorded: { func: DmmFunc; fahrenheit: boolean; rangeMax?: number; tc?: TcType } | null; // what the recording holds (no `tc`: type K)
  // A recording found in storage at page load, not restored or discarded yet (io/saved.ts).
  savedOffer: { func: DmmFunc; fahrenheit: boolean; tc?: TcType; valid: number; last: number; known: boolean } | null;
  saveState: { kind: 'idle' } | { kind: 'saved'; at: number } | { kind: 'off'; why: SaveOff };
  junctionNeeded: boolean; // CONF:TEMP was refused: Type K has no cold junction configured

  scope: {
    sweep: Sweep;
    ch: [Channel, Channel];
    tb: number; // index into TIMEBASES
    hoff: number; // seconds, time at screen centre
    trig: ScopeTrig;
    mdepth: number;
    roll: boolean;
    interleave: 'OFF' | 'ON' | 'AUTO'; // AUTO: the firmware's rule (both boards, measured ZT703S 0.21.9)
  };
  scopeStatus: {
    stat: string; srate: number; lastSweep: 'AUTO' | 'NORM';
    fcnt: [number, number]; // hardware counter per channel (CHANn:FCNT?), NaN when not settled
    qual: string; // counter quality, trigger channel only (MEAS:FCNT:QUAL?)
    interleave: { active: boolean; blockers: number } | null; // ACQ:INT:STAT?
    capture: { active: boolean; seq: number; since: number }; // ACQ:PROG?; since = host time this record started
  };

  // The meter's decoder setup (FW.v022, device.ts DEC_FIELDS), synced like the other slices (io/decoder.ts).
  dec: DecSetup;
  gen: { shape: Shape; freq: number; duty: number; prof: 'DED' | 'LOW' | 'HIGH' | 'CUST'; low: number; high: number; drive: 'FACT' | 'PWM'; amp: number; out: boolean; startup: boolean };
  bode: { start: number; stop: number; custom: boolean; ppd: number; count: number; running: boolean; stopping: boolean; progress: number; at: number | null; points: { f: number; db: number; ph: number }[] };

  set: (p: Partial<State>) => void;
  patch: <K extends 'dmm' | 'scope' | 'gen' | 'dec' | 'bode'>(k: K, p: Partial<State[K]>) => void;
};

// What a reload or close would lose: the DMM log and Bode results exist only in memory.
export const unsavedData = (s: State) => s.dstats.n > 0 || s.bode.running || s.bode.points.length > 0;

// Why MATH can't be shown now, null when it can. MATH pairs both channels of one WAV:FRAM? acquisition (as X-Y):
// slower records come per channel, two acquisitions while running.
export function mathBlocker(st: Pick<State, 'scope' | 'idn' | 'xy'>): string | null {
  if (!fwHas(st.idn?.fw, 'desktop')) return t('MATH needs firmware 0.21.9 or newer (both channels from one acquisition)');
  if (!(st.scope.ch[0].on && st.scope.ch[1].on)) return t('MATH needs CH1 and CH2 on');
  if (st.scope.tb > XY_TB_MAX) return t('MATH needs 100 ms/div or faster');
  return st.xy ? t('MATH is a Y-T trace') : null;
}
export const mathShown = (st: State) => st.math.op !== 'OFF' && !mathBlocker(st);

// View-only: no SCPI, no loop restart, no profile change; the instrument's loop reads it each pass.
export const setWorkspace = <M extends Mode>(mode: M, id: (typeof WORKSPACES)[M][number]['id']) =>
  useDev.setState((s) => ({ workspace: { ...s.workspace, [mode]: id } }));

export const useDev = create<State>((set) => ({
  link: 'disconnected',
  error: null,
  errors: 0,
  idn: null,
  fwWarn: null,
  model: 'ZT703S',
  profile: 'DS1052',
  via: 'usb',
  voltWarn: null,
  signal: SIGNAL_NONE,
  par: false,
  mode: 'scope',
  remote: false,
  console: false,
  consoleLog: [],
  shot: false,
  lease: null,
  update: false,
  stats: '',
  theme: 'dark',
  themeChoice: 'system',
  cursors: 'OFF',
  scopeFolds: ['ch0', 'hor', 'trig'],
  scopeMeas: ['0:freq', '0:amp', '0:vpp', '0:duty', '1:freq', '1:amp', '1:vpp', '1:duty'], // the device's own set
  workspace: {},
  test: { refs: {}, rows: [], captured: 0, dropped: 0, sound: false, phase: 'none' },
  trendWin: 60,
  trendY: null,
  fft: false,
  fftWin: 'HANN',
  fftScale: 'DBV',
  fftSrc: 0,
  fftSpan: 'AUTO',
  fftMarkers: false,
  decoder: null,
  xy: false,
  xyStyle: 'dots',
  math: { op: 'OFF', scale: 1, offsetDiv: 0 },
  zoom: null,
  bodeCursors: false,
  logging: false,
  armed: false,
  trig: NO_TRIG,

  dmm: { func: 'VDC', auto: true, range: 0, hold: false, holdMode: 'MAN', rel: false, cj: null, tcType: null },
  ranges: [],
  fahrenheit: false,
  tc: null,
  tcCj: 25,
  reading: null,
  recRev: 0,
  dstats: emptyStats(),
  recorded: null,
  junctionNeeded: false,
  savedOffer: null,
  saveState: { kind: 'idle' },

  scope: {
    sweep: 'AUTO',
    ch: [
      { on: true, coup: 'DC', probe: 1, vdivMv: 1000, offsetDiv: 0 },
      { on: false, coup: 'DC', probe: 1, vdivMv: 1000, offsetDiv: 0 },
    ],
    tb: 15,
    hoff: 0,
    trig: { type: 'EDGE', src: 1, slope: 'POS', level: 0, nrej: false, pos: 50, when: 'GRE', tLow: 1e-6, tUpp: 1e-5, lvLow: 0, lvHigh: 0 },
    mdepth: 131072,
    roll: false,
    interleave: 'OFF',
  },
  scopeStatus: { stat: '—', srate: NaN, lastSweep: 'AUTO', fcnt: [NaN, NaN], qual: '', interleave: null, capture: { active: false, seq: NaN, since: 0 } },

  dec: { prot: 'OFF', ...DEC_DEFAULTS },
  gen: { shape: 'SIN', freq: 1000, duty: 50, prof: 'DED', low: 0, high: 4095, drive: 'FACT', amp: 3, out: false, startup: false },
  bode: { start: 10, stop: 100_000, custom: false, ppd: 10, count: 100, running: false, stopping: false, progress: 0, at: null, points: [] },

  set: (p) => set(p),
  patch: (k, p) => set((s) => ({ [k]: { ...s[k], ...p } }) as Partial<State>),
}));
