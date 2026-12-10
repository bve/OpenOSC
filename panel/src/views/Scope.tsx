import { clsx } from 'clsx';
import { AudioWaveform, ChevronDown, Crosshair, Eraser, FileUp, Info, Download, FileSpreadsheet, ImageDown, Keyboard, Layers, ListChecks, RotateCcw, Snowflake, Sparkles, Waves, Zap, ZoomIn, type LucideIcon } from 'lucide-react';
import { useCallback, useEffect, useRef, useState } from 'react';
import { genHalvesScope, HALVED_NOTE, interleaveBlockers, MEM_DEPTHS, probesFor, TIMEBASES, vdiv, VDIV_MV } from '../device';
import { approxFreq, type Refs } from '../dsp';
import { fmtStable, fmtTime, fmtVolt } from '../format';
import * as io from '../io';
import { t } from '../i18n';
import { mathShown, useDev, type Channel, type CursorMode, type State } from '../store';
import { colors } from '../theme';
import { Btn, CH_COLOR, Columns, M, Panel, Row, Seg, Select, Slider, Stepper, Toggle } from '../ui';
import { CaptureButtons, ChannelSwitch, Coupling, Fold, HorizontalFold, KEYS_HELP, TriggerFold, useFold, useScopeKeys } from './ScopeCapture';
import { fftPngText, FONT, SpectrumPanel, SpectrumReadout, wrap } from './ScopeFft';
import { trigText } from './ScopeTrigger';
import { MeasPicker, MeasTable, useFrameTick } from './ScopeMeas';
import { MATH_COLOR, MathControls, MathFold, mathLabel } from './ScopeMath';
import { ScopeOverview } from './ScopeOverview';
import { useShown, useXyGuard, XyControls } from './ScopeXy';
import { draw, hasT, hasV, isRolling, timeWindow, type Cur, type CurLine } from './scopeCanvas';

const CURSOR_OPTS: { id: CursorMode; label: string }[] = [{ id: 'OFF', label: 'Off' }, { id: 'T', label: 'Time' }, { id: 'V', label: 'Level' }, { id: 'TV', label: 'Both' }];
const CURSOR_CLASS: Record<CursorMode, string | false> = { OFF: false, T: 'cursor-ew-resize', V: 'cursor-ns-resize', TV: 'cursor-crosshair' };

function nearestLine(c: Cur, mode: CursorMode, x: number, y: number, w: number, h: number): CurLine {
  const lines: [CurLine, number][] = [];
  if (hasT(mode)) lines.push(['a', Math.abs(x - c.a) * w], ['b', Math.abs(x - c.b) * w]);
  if (hasV(mode)) lines.push(['ya', Math.abs(y - c.ya) * h], ['yb', Math.abs(y - c.yb) * h]);
  return lines.reduce((m, l) => (l[1] < m[1] ? l : m))[0];
}

export function Scope() {
  const s = useDev((st) => st.scope);
  // Not the whole scopeStatus: it is a new object every status poll (500 ms), and this is the whole view.
  const stat = useDev((st) => st.scopeStatus.stat);
  const srate = useDev((st) => st.scopeStatus.srate);
  const halved = genHalvesScope(useDev((st) => st.model), useDev((st) => st.gen));
  const patch = useDev((st) => st.patch);
  const { xy, cursors: shownCursors, fft: showFft } = useShown();
  const [toast, setToast] = useState<string | null>(null);
  const [picking, setPicking] = useState(false);
  const [refs, setRefs] = useState(io.scopeData.refs); // the labels' and menu's copy; RefMenu sets both
  const canvas = useRef<HTMLCanvasElement>(null);
  const cur = useRef<Cur>({ a: 0.3, b: 0.7, ya: 0.3, yb: 0.55, drag: null });
  const fftCanvas = useRef<HTMLCanvasElement>(null);
  const onDrag = useRef(() => {}); // the cursor readouts follow a drag (set by Measurements)
  const panX = useRef<number | null>(null); // a pan drag's last pointer x
  const pans = stat === 'STOP' && !xy && shownCursors === 'OFF';

  const set = (p: Partial<typeof s>) => patch('scope', p);
  const setCh = (i: 0 | 1, p: Partial<Channel>) => {
    const ch = [...s.ch] as [Channel, Channel];
    ch[i] = { ...ch[i], ...p };
    set({ ch });
  };
  const say = (m: string, ms = 3000) => { setToast(m); setTimeout(() => setToast((prev) => (prev === m ? null : prev)), ms); };
  const auto = async () => { setToast(t('Auto setup… (frame reads paused)')); say(await io.scopeAuto(), 4000); };
  const closePicker = useCallback(() => setPicking(false), []);
  const save = async (fmt: ExportFmt) => {
    if (fmt === 'png') return savePng(canvas.current!, showFft ? fftCanvas.current : null);
    setToast(t('Fetching full record…'));
    await io.exportScope(fmt);
    setToast(null);
  };

  useDrawLoop(canvas, cur);
  useWheelZoom(canvas);
  useXyGuard();
  useScopeKeys(say, true);

  const onPointer = (e: React.PointerEvent<HTMLCanvasElement>) => {
    if (shownCursors === 'OFF') return pans && panDrag(e, panX);
    const r = e.currentTarget.getBoundingClientRect();
    const x = (e.clientX - r.left) / r.width, y = (e.clientY - r.top) / r.height;
    const c = cur.current;
    if (e.type === 'pointerdown') {
      c.drag = nearestLine(c, shownCursors, x, y, r.width, r.height);
      e.currentTarget.setPointerCapture(e.pointerId);
    }
    if (e.type === 'pointerup') c.drag = null;
    if (c.drag) {
      c[c.drag] = Math.min(1, Math.max(0, c.drag.startsWith('y') ? y : x));
      onDrag.current();
    }
  };

  return (
    <div className="grid gap-4 xl:grid-cols-[1fr_340px]">
      <div className="min-w-0 space-y-3">
        <div className="flex flex-wrap items-center gap-2">
          <CaptureButtons>
            <Btn onClick={() => void io.scopeForce()} disabled={stat !== 'WAIT'} title="TFORce"><Zap size={13} /> {t('Force')}</Btn>
            <Btn onClick={() => void auto()}><Sparkles size={13} /> {t('Auto')}</Btn>
          </CaptureButtons>
          {toast && <span className="text-xs text-muted">{toast}</span>}
          <PlotTools onExport={(fmt) => void save(fmt)} refs={refs} onRefs={() => setRefs(io.scopeData.refs)} say={say} />
        </div>

        <div className="relative overflow-hidden rounded-lg border border-border bg-plot">
          <PlotHeader s={s} srate={srate} halved={halved} />
          <canvas
            ref={canvas}
            onPointerDown={onPointer}
            onPointerMove={onPointer}
            onPointerUp={onPointer}
            className={clsx(canvasClass(showFft, shownCursors, xy), pans && 'cursor-grab active:cursor-grabbing')}
          />
          <ChannelLabels s={s} xy={xy} refs={refs} />
          {picking && <MeasPicker onClose={closePicker} />}
        </div>
        <ScopeOverview />

        {showFft && <SpectrumPanel canvas={fftCanvas} />}

        <Measurements cur={cur} onDrag={onDrag} onPick={() => setPicking(true)} />
      </div>

      <Sidebar s={s} set={set} setCh={setCh} say={say} />
    </div>
  );
}


// Zoomed: the window's time/div and how far in from the normal screen (Fit may be wider than it: × below 1).
function zoomText(st: State): string | null {
  const z = io.heldZoom(st), r = io.scopeData.record;
  if (!z || !r) return null;
  const k = io.screenWindow(r.samples, r.interval, r.origin0, st.scope).len / z.len;
  return `${fmtTime((z.len * r.interval) / 10)}/div · zoom ×${k >= 10 ? Math.round(k) : +k.toPrecision(2)}`;
}
const tdivText = (st: State) => zoomText(st) ?? `${fmtTime(TIMEBASES[st.scope.tb])}/div`;

function PlotHeader({ s, srate, halved }: { s: State['scope']; srate: number; halved: boolean }) {
  const tdiv = useDev(tdivText), zoomed = useDev((st) => io.heldZoom(st) !== null);
  return (
    <div className="pointer-events-none absolute inset-x-0 top-0 z-10 flex justify-between px-3 py-1.5 font-mono text-[11px] text-muted">
      <span>
        <span className={clsx(zoomed && 'text-accent')}>{tdiv}</span> · {fmtSps(srate)}{halved && <span className="text-amber" title={t(HALVED_NOTE)}> {t('(GEN: max /2)')}</span>} · {t('{n}K pts', { n: (s.mdepth / 1024).toFixed(0) })}
        {!isRolling(s) && s.mdepth / srate > 1 && <CaptureAge />}
      </span>
      <span>T {trigText(s.trig)}</span>
    </div>
  );
}

const canvasClass = (short: boolean, cursors: CursorMode, xy: boolean) => clsx(
  'block', short ? 'h-[clamp(240px,40vh,460px)]' : 'h-[clamp(320px,58vh,680px)]', CURSOR_CLASS[cursors],
  xy ? 'mx-auto aspect-5/4 max-w-full' : 'w-full', // X-Y: square divisions, so a circle stays round
);

function ChannelLabels({ s, xy, refs }: { s: State['scope']; xy: boolean; refs: Refs }) {
  const math = useDev((st) => (mathShown(st) ? st.math : null));
  return (
    <div className="pointer-events-none absolute inset-x-0 bottom-0 flex gap-4 px-3 py-1.5 font-mono text-[11px]">
      {s.ch.map((c, i) => c.on && (
        <span key={i} style={{ color: CH_COLOR[i] }}>{xy && (i ? 'Y ' : 'X ')}CH{i + 1} {fmtVolt(vdiv(c))}/div {c.coup} ×{c.probe}</span>
      ))}
      {math && <span style={{ color: MATH_COLOR }}>{mathLabel(math)}</span>}
      {!xy && refs.map((r, i) => r && <span key={`r${i}`} className="opacity-60" style={{ color: CH_COLOR[i] }} title={t("Reference on CH{n}'s scale", { n: i + 1 })}>R{i + 1}</span>)}
    </div>
  );
}

// The view tools: Y-T/XY first; cursors, FFT and references only in Y-T.
function PlotTools({ onExport, refs, onRefs, say }: { onExport: (fmt: ExportFmt) => void; refs: Refs; onRefs: () => void; say: (m: string) => void }) {
  const cursors = useDev((st) => st.cursors);
  const fft = useDev((st) => st.fft);
  const xy = useDev((st) => st.xy);
  const setView = useDev((st) => st.set);
  return (
    <div className="ml-auto flex flex-wrap items-center gap-2">
      <XyControls />
      {!xy && <>
        <span className="flex items-center gap-1.5 text-xs text-muted"><Crosshair size={13} /><Seg size="xs" value={cursors} options={CURSOR_OPTS.map((o) => ({ ...o, label: t(o.label) }))} onChange={(c) => setView({ cursors: c })} /></span>
        <Btn active={fft} onClick={() => setView({ fft: !fft })}><Waves size={13} /> FFT</Btn>
        <MathControls />
        <RefMenu refs={refs} onChange={onRefs} say={say} />
        <ZoomButtons />
      </>}
      <span role="img" aria-label={t(KEYS_HELP)} title={t(KEYS_HELP)} className="text-muted"><Keyboard size={15} /></span>
      <ExportMenu onExport={onExport} />
    </div>
  );
}

// Zoom of a stopped record (also the wheel, a drag with cursors Off, Esc). Disabled while running.
function ZoomButtons() {
  const stopped = useDev((st) => st.scopeStatus.stat === 'STOP'), zoomed = useDev((st) => io.heldZoom(st) !== null);
  const step = (dir: 1 | -1) => io.zoomScope({ step: dir, at: 0.5 });
  return (
    <span className="flex items-center gap-1" title={stopped ? undefined : t('Stop or Single to zoom')}>
      <ZoomIn size={13} className="text-muted" />
      <Btn onClick={() => step(1)} disabled={!stopped} title={stopped ? t('Zoom out (wheel)') : undefined}>−</Btn>
      <Btn onClick={() => step(-1)} disabled={!stopped} title={stopped ? t('Zoom in (wheel over the plot)') : undefined}>+</Btn>
      <Btn onClick={() => io.zoomScope({ fit: true })} disabled={!stopped} title={stopped ? t('The whole record') : undefined}>{t('Fit')}</Btn>
      <Btn onClick={io.resetZoom} disabled={!zoomed} title={zoomed ? t('The normal 10-division screen (Esc)') : undefined}>{t('Reset')}</Btn>
    </span>
  );
}

type ExportFmt = 'csv' | 'png' | 'sr';
const EXPORTS: { fmt: ExportFmt; Icon: LucideIcon; label: string; hint: string }[] = [
  { fmt: 'csv', Icon: FileSpreadsheet, label: 'CSV', hint: 'Full record, for a spreadsheet' },
  { fmt: 'png', Icon: ImageDown, label: 'PNG', hint: 'Plot image, as shown' },
  { fmt: 'sr', Icon: AudioWaveform, label: 'PulseView (.sr)', hint: 'Full record, for PulseView or sigrok-cli' },
];

// A native popover like the theme menu: Escape or a click outside closes it, and so does a pick.
function ExportMenu({ onExport }: { onExport: (fmt: ExportFmt) => void }) {
  const menu = useRef<HTMLDivElement>(null);
  return (
    <>
      <Btn popoverTarget="scope-export" title={t('Save the full record or the plot')} className="[anchor-name:--export]">
        <Download size={13} /> {t('Export')} <ChevronDown size={12} />
      </Btn>
      <div ref={menu} id="scope-export" popover="auto" className="inset-auto mt-1 mr-0 w-64 rounded-md border border-border bg-panel p-1 text-xs text-fg shadow-xl [position-anchor:--export] [position-area:bottom_span-left]">
        {EXPORTS.map(({ fmt, Icon, label, hint }) => (
          <button key={fmt} onClick={() => { menu.current?.hidePopover(); onExport(fmt); }} className="flex w-full items-center gap-2.5 rounded px-2 py-1.5 text-left hover:bg-surface">
            <Icon size={15} className="shrink-0 text-muted" />
            <span className="flex flex-col">
              <span className="font-semibold">{label}</span>
              <span className="text-[11px] text-muted">{t(hint)}</span>
            </span>
          </button>
        ))}
      </div>
    </>
  );
}

const MENU_ITEM = 'flex w-full items-center gap-2.5 rounded px-2 py-1.5 text-left hover:bg-surface disabled:opacity-40 disabled:hover:bg-transparent';

// Reference waveforms R1/R2 (io.scopeData.refs): the trace on screen held, or this app's CSV export loaded back.
function RefMenu({ refs, onChange, say }: { refs: Refs; onChange: () => void; say: (m: string) => void }) {
  const ch = useDev((st) => st.scope.ch);
  const menu = useRef<HTMLDivElement>(null), file = useRef<HTMLInputElement>(null);
  const pick = (act: () => string | null | void) => {
    menu.current?.hidePopover();
    const msg = act();
    onChange();
    if (msg) say(msg);
  };
  const load = async (f: File) => {
    const err = io.loadRefCsv(await f.text());
    onChange();
    say(err ? `${f.name}: ${err}` : t('{name} loaded', { name: f.name }));
  };
  const items: { Icon: LucideIcon; label: string; hint: string; off: boolean; act: () => void }[] = [
    ...([0, 1] as const).map((i) => ({
      Icon: Snowflake, label: t('Freeze CH{n} as R{n}', { n: i + 1 }), hint: t('The CH{n} trace on screen', { n: i + 1 }), off: !ch[i].on,
      act: () => pick(() => (io.freezeRef(i) ? null : t('No CH{n} trace to freeze yet', { n: i + 1 }))),
    })),
    { Icon: FileUp, label: t('Load CSV…'), hint: t('A CSV exported here: CH1 → R1, CH2 → R2'), off: false, act: () => { menu.current?.hidePopover(); file.current?.click(); } },
    ...([0, 1] as const).map((i) => ({ Icon: Eraser, label: t('Clear R{n}', { n: i + 1 }), hint: '', off: !refs[i], act: () => pick(() => io.clearRef(i)) })),
  ];
  return (
    <>
      <Btn popoverTarget="scope-refs" title={t('Reference waveforms: hold a trace to compare against')} className="[anchor-name:--refs]">
        <Layers size={13} /> {t('Reference')} <ChevronDown size={12} />
      </Btn>
      <div ref={menu} id="scope-refs" popover="auto" className="inset-auto mt-1 mr-0 w-64 rounded-md border border-border bg-panel p-1 text-xs text-fg shadow-xl [position-anchor:--refs] [position-area:bottom_span-left]">
        {items.map(({ Icon, label, hint, off, act }) => (
          <button key={label} disabled={off} onClick={act} className={MENU_ITEM}>
            <Icon size={15} className="shrink-0 text-muted" />
            <span className="flex flex-col">
              <span className="font-semibold">{label}</span>
              {hint && <span className="text-[11px] text-muted">{hint}</span>}
            </span>
          </button>
        ))}
      </div>
      <input ref={file} type="file" accept=".csv,text/csv" hidden onChange={(e) => { const f = e.target.files?.[0]; e.target.value = ''; if (f) void load(f); }} />
    </>
  );
}

function CaptureAge() {
  const capture = useDev((st) => st.scopeStatus.capture);
  const waiting = useDev((st) => st.scopeStatus.stat === 'WAIT');
  if (!capture.active) return null;
  return <span className="text-amber"> · {waiting ? t('waiting {n} s', { n: Math.round((performance.now() - capture.since) / 1000) }) : t('capturing {n} s', { n: Math.round((performance.now() - capture.since) / 1000) })}</span>;
}

function InterleaveState({ requested, state }: { requested: State['scope']['interleave']; state: State['scopeStatus']['interleave'] }) {
  if (requested === 'OFF' || !state) return null;
  if (state.active) return <p className="text-[11px] text-success">{t('Interleave in force')}</p>;
  const why = interleaveBlockers(state.blockers);
  return <p className="text-[11px] text-amber">{why.length ? t('Not in force: {why}', { why: why.join(', ') }) : t('Not in force')}</p>;
}

function ChannelBody({ i, c, onChange }: { i: 0 | 1; c: Channel; onChange: (p: Partial<Channel>) => void }) {
  const color = CH_COLOR[i], probes = useDev((s) => probesFor(s.idn?.fw));
  return (
    <div className={clsx('space-y-3', !c.on && 'pointer-events-none opacity-40')}>
      <Stepper label={t('Volts/div')} value={VDIV_MV.indexOf(c.vdivMv)} count={VDIV_MV.length} display={fmtVolt(vdiv(c))} color={color} onChange={(k) => onChange({ vdivMv: VDIV_MV[k] })} />
      <Slider label={t('Position')} value={c.offsetDiv} min={-4} max={4} step={0.05} show={`${c.offsetDiv.toFixed(2)} div`} color={color} onChange={(offsetDiv) => onChange({ offsetDiv })} />
      <Row label={t('Probe')}>
        <Select label={t('CH{n} probe', { n: i + 1 })} value={c.probe} options={probes.map((p) => ({ id: p, label: `×${p}` }))} onChange={(probe) => onChange({ probe })} />
      </Row>
    </div>
  );
}

function Sidebar({ s, set, setCh, say }: {
  s: State['scope']; set: (p: Partial<State['scope']>) => void; setCh: (i: 0 | 1, p: Partial<Channel>) => void; say: (m: string) => void;
}) {
  const folds = [useFold('ch0'), useFold('ch1')];
  const acq = useFold('acq');
  const srate = useDev((st) => st.scopeStatus.srate);
  return (
    <aside className="space-y-2">
      {([0, 1] as const).map((i) => {
        const c = s.ch[i];
        const summary = c.on ? `${fmtVolt(vdiv(c))}/div · ${c.coup} · ×${c.probe} · ${c.offsetDiv.toFixed(2)} div` : t('off');
        return (
          <Fold key={i} title={`CH${i + 1}`} color={CH_COLOR[i]} lead={<ChannelSwitch i={i} />} tail={<Coupling i={i} />} summary={summary} {...folds[i]}>
            <ChannelBody i={i} c={c} onChange={(p) => setCh(i, p)} />
          </Fold>
        );
      })}
      <MathFold />
      <HorizontalFold />
      <TriggerFold say={say} />
      <Fold title={t('Acquisition')} summary={`${(s.mdepth / 1024).toFixed(0)}K · ${fmtSps(srate)}${s.roll ? ` · ${t('roll')}` : ''}`} {...acq}>
        <AcquisitionBody s={s} set={set} />
      </Fold>
    </aside>
  );
}

function AcquisitionBody({ s, set }: { s: State['scope']; set: (p: Partial<State['scope']>) => void }) {
  const status = useDev((st) => st.scopeStatus);
  const model = useDev((st) => st.model);
  const halved = genHalvesScope(model, useDev((st) => st.gen));
  const depths = MEM_DEPTHS.map((d) => (s.ch[0].on && s.ch[1].on ? d / 2 : d));
  return (
    <div className="space-y-3">
      <Row label={t('Points / channel')}>
        <Select label={t('Memory depth')} value={depths.reduce((b, d) => (Math.abs(d - s.mdepth) < Math.abs(b - s.mdepth) ? d : b))} options={depths.map((d) => ({ id: d, label: `${d / 1024}K` }))} onChange={(mdepth) => set({ mdepth })} />
      </Row>
      <Row label={t('Sample rate')}><span className="font-mono">{fmtSps(status.srate)}</span></Row>
      {halved && <p className="flex gap-1.5 text-[11px] text-amber"><Info size={13} className="shrink-0" /> {HALVED_NOTE}</p>}
      <Toggle label={t('Roll mode (slow timebases)')} on={s.roll} onChange={(roll) => set({ roll })} />
      <Row label={t('CH1 interleave')}>
        <Seg
          size="xs" value={s.interleave} onChange={(interleave) => set({ interleave })}
          options={[{ id: 'OFF', label: t('Off') }, { id: 'ON', label: t('On'), disabled: s.ch[1].on }, { id: 'AUTO', label: t('Auto') }]}
        />
      </Row>
      <InterleaveState requested={s.interleave} state={status.interleave} />
      <p className="text-[11px] text-muted">{model === 'ZT703S' ? t('On: CH1 at 200 MSa/s with CH2 off (experimental on the ZT703S). Auto: CH1 alone at 10 or 25 ns/div.') : t('On: CH1 at 200 MSa/s with CH2 off. Auto: CH1 alone at 10 or 25 ns/div.')}</p>
    </div>
  );
}


// A cursor drag re-renders only this panel, not the whole Scope view.
function Measurements({ cur, onDrag, onPick }: { cur: React.RefObject<Cur>; onDrag: React.RefObject<() => void>; onPick: () => void }) {
  const s = useDev((st) => st.scope);
  const zoom = useDev(io.heldZoom);
  const { cursors, fft } = useShown();
  useFrameTick(); // ΔT follows the frame's span
  const [, setDragTick] = useState(0);
  useEffect(() => { onDrag.current = () => setDragTick((n) => n + 1); }, [onDrag]);
  const exps = useRef(new Map<string, number>()); // sticky SI prefix per readout (fmtStable)
  const f0 = io.scopeData.frames[0];
  const c = cur.current;
  const dt = (c.b - c.a) * timeWindow(s, f0, zoom).span;
  const fmt = (key: string, v: number, unit: string, digits: number) => {
    const r = fmtStable(v, unit, digits, exps.current.get(key));
    exps.current.set(key, r.exp);
    return r.text;
  };
  return (
    <Panel>
      <div className="grid gap-y-2.5 font-mono text-xs">
        <div className="flex items-start gap-2">
          <div className="min-w-0 flex-1"><MeasTable /></div>
          <Btn onClick={onPick} title={t('Choose the readouts shown here (all of them, with their current values)')}><ListChecks size={13} /> {t('Measure')}</Btn>
          <Btn onClick={io.resetMeasStats} title={t('Restart min, max, mean, σ and n (a setting change does it too)')}><RotateCcw size={13} /> {t('Reset')}</Btn>
        </div>
        {fft && <SpectrumReadout />}
        {cursors !== 'OFF' && (
          <Columns className="border-t border-border pt-1.5 text-accent" head={<span className="font-bold" title={t('drag the lines on the plot')}>{t('CUR')}</span>}>
            {hasT(cursors) && [<M key="dt" l="ΔT" v={fmt('dt', Math.abs(dt), 's', 4)} />, <M key="1dt" l="1/ΔT" v={fmt('1dt', dt ? 1 / Math.abs(dt) : NaN, 'Hz', 4)} />]}
            {hasV(cursors) && s.ch.map((ch, i) => ch.on && <M key={i} l={`ΔV CH${i + 1}`} v={fmt(`dv${i}`, Math.abs(c.yb - c.ya) * 8 * vdiv(ch), 'V', 4)} />)}
          </Columns>
        )}
      </div>
    </Panel>
  );
}

// Cursors Off on a stopped record: a drag pans it, by the screen fractions the pointer moves.
function panDrag(e: React.PointerEvent<HTMLCanvasElement>, last: React.RefObject<number | null>) {
  if (e.type === 'pointerdown') { last.current = e.clientX; e.currentTarget.setPointerCapture(e.pointerId); }
  else if (e.type === 'pointerup') last.current = null;
  else if (last.current !== null) {
    io.zoomScope({ pan: -(e.clientX - last.current) / e.currentTarget.clientWidth });
    last.current = e.clientX;
  }
}

// The wheel (and trackpad pinch, ctrl+wheel) zooms a stopped record around the pointer, one 1-2-5 step per notch.
// React's wheel listener is passive: this one isn't, so the page never scrolls under the Y-T plot.
const WHEEL_STEP = 50; // px of wheel delta a step (a mouse notch is ~100)
function useWheelZoom(ref: React.RefObject<HTMLCanvasElement | null>) {
  useEffect(() => {
    const c = ref.current!;
    let acc = 0;
    const onWheel = (e: WheelEvent) => {
      const st = useDev.getState();
      if (st.xy) return;
      e.preventDefault();
      acc += (e.deltaMode ? 40 * e.deltaY : e.deltaY) * (e.ctrlKey ? 4 : 1); // lines → px; a pinch sends small deltas
      if (st.scopeStatus.stat !== 'STOP' || Math.abs(acc) < WHEEL_STEP) return;
      io.zoomScope({ step: acc > 0 ? 1 : -1, at: (e.clientX - c.getBoundingClientRect().left) / c.clientWidth });
      acc = 0;
    };
    c.addEventListener('wheel', onWheel, { passive: false });
    return () => c.removeEventListener('wheel', onWheel);
  }, [ref]);
}

// rAF loop reads io.scopeData and the store directly: frames never go through React state. It draws
// only when something drawn changed: a new frame array, the settings, the cursors, the canvas size.
function useDrawLoop(ref: React.RefObject<HTMLCanvasElement | null>, cur: React.RefObject<Cur>) {
  useEffect(() => {
    let raf = 0, last: unknown[] = [];
    const loop = () => {
      raf = requestAnimationFrame(loop);
      const st = useDev.getState(), c = ref.current!, k = cur.current;
      const math = mathShown(st), zoom = io.heldZoom(st);
      const now = [io.scopeData.frames, io.scopeData.refs, io.scopeData.math, math, st.math, st.scope, zoom, st.cursors, st.xy, st.xyStyle, st.theme, k.a, k.b, k.ya, k.yb, c.clientWidth, c.clientHeight, devicePixelRatio];
      if (now.every((v, i) => v === last[i])) return;
      last = now;
      draw(c, st.scope, io.scopeData.frames, io.scopeData.refs, math ? { frame: io.scopeData.math, ...st.math } : null, k, st.cursors, st.xy ? st.xyStyle : null, zoom);
    };
    raf = requestAnimationFrame(loop);
    return () => cancelAnimationFrame(raf);
  }, [ref, cur]);
}

function fmtSps(r: number) {
  if (!Number.isFinite(r)) return '— Sa/s';
  return r >= 1e6 ? `${+(r / 1e6).toPrecision(3)} MSa/s` : r >= 1e3 ? `${+(r / 1e3).toPrecision(3)} kSa/s` : `${+r.toPrecision(3)} Sa/s`;
}

// The plot as on screen (FFT too when shown) on the plot's background, with the settings, basic
// readouts per channel and the notes for readings known to be off written below.
function savePng(trace: HTMLCanvasElement, spectrum: HTMLCanvasElement | null) {
  const dpr = devicePixelRatio || 1, pad = 8 * dpr, row = 16 * dpr, W = trace.width;
  const out = document.createElement('canvas'), g = out.getContext('2d')!;
  g.font = FONT(dpr);
  const lines = pngLines(g, W - 2 * pad, spectrum !== null);
  const top = trace.height + (spectrum?.height ?? 0);
  out.width = W; // resizing resets the context
  out.height = top + lines.length * row + 2 * pad;
  g.fillStyle = colors().plot;
  g.fillRect(0, 0, out.width, out.height);
  g.drawImage(trace, 0, 0);
  if (spectrum) g.drawImage(spectrum, 0, trace.height);
  g.font = FONT(dpr);
  lines.forEach(({ text, color }, i) => { g.fillStyle = color; g.fillText(text, pad, top + pad + row * (i + 0.75)); });
  out.toBlob((b) => b && io.download(`scope-${Date.now()}.png`, b), 'image/png');
}

function pngLines(g: CanvasRenderingContext2D, width: number, withFft: boolean) {
  const { scope: s, scopeStatus, xy } = useDev.getState();
  const lines: { text: string; color: string }[] = [], notes: string[] = [];
  const add = (parts: string[], sep: string, color: string) => { for (const text of wrap(g, parts, sep, width)) lines.push({ text, color }); };
  add([
    tdivText(useDev.getState()), fmtSps(scopeStatus.srate), t('{n}K pts', { n: (s.mdepth / 1024).toFixed(0) }),
    t('trigger {trig}', { trig: trigText(s.trig) }),
  ], ' · ', colors().muted);
  s.ch.forEach((c, i) => {
    if (!c.on) return;
    const m = io.scopeData.meas[i];
    const parts = [`${xy ? (i ? 'Y ' : 'X ') : ''}CH${i + 1} ${fmtVolt(vdiv(c))}/div ${c.coup} ×${c.probe}`];
    if (m) {
      parts.push(t('Freq {value}', { value: `${approxFreq(m.src) ? '≈ ' : ''}${fmtStable(m.freq, 'Hz', 5).text}` }), t('Vpp {value}', { value: fmtStable(m.vpp, 'V', 4).text }));
      if (m.clipped) notes.push(t('CH{n} clipped: Vpp reads low. Raise volts/div or move the trace.', { n: i + 1 }));
    }
    add(parts, '   ', colors().ch[i]);
  });
  const st = useDev.getState();
  if (mathShown(st)) add([mathLabel(st.math)], ' ', colors().math);
  if (!xy) io.scopeData.refs.forEach((r, i) => r && add([t("R{n} (dashed): reference on CH{n}'s scale", { n: i + 1 })], ' ', colors().ch[i]));
  if (withFft) {
    const fft = fftPngText();
    add(fft.cells, '   ', colors().fft);
    notes.push(...fft.notes);
  }
  for (const note of notes) add(note.split(' '), ' ', colors().amber);
  return lines;
}
