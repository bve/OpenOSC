// The Y-T trace canvas: grid, traces, level and trigger markers, cursors (X-Y: ScopeXy's drawXy).
// Pure drawing from the frames and settings it is given; Scope's useDrawLoop decides when.
import { decidesHigh, isBand, TIMEBASES, vdiv } from '../device';
import { pointTime, triggered, type Frame, type RecordWindow, type Refs } from '../dsp';
import type { Channel, CursorMode, State, XyStyle } from '../store';
import { colors } from '../theme';
import { strokeGrid } from '../ui';
import { drawXy } from './ScopeXy';
import { t } from '../i18n';

// Roll runs with Auto sweep from 200 ms/div (wiki: Oscilloscope → Roll mode), Edge trigger only
// (firmware request.hpp rolling(): a qualified type takes finite records).
export const isRolling = (s: State['scope']) => s.roll && s.sweep === 'AUTO' && TIMEBASES[s.tb] >= 0.2 && s.trig.type === 'EDGE';

// Cursor lines: time a/b and level ya/yb, normalized to the plot (0 = left / top).
export type CurLine = 'a' | 'b' | 'ya' | 'yb';
export type Cur = Record<CurLine, number> & { drag: CurLine | null };
export const hasT = (m: CursorMode) => m === 'T' || m === 'TV';
export const hasV = (m: CursorMode) => m === 'V' || m === 'TV';

// The MATH trace to draw (only while shown: mathShown) on its own scale and position.
type MathTrace = { frame: Frame | null } & State['math'];
type Zoom = State['zoom']; // a stopped record's (io heldZoom), else null

// xyStyle: null draws Y-T, else X-Y in that style (no markers, no cursors, no references, no MATH).
export function draw(c: HTMLCanvasElement, s: State['scope'], frames: Frame[], refs: Refs, math: MathTrace | null, cur: Cur, cursors: CursorMode, xyStyle: XyStyle | null, zoom: Zoom) {
  const dpr = devicePixelRatio || 1;
  const W = Math.round(c.clientWidth * dpr), H = Math.round(c.clientHeight * dpr);
  if (c.width !== W || c.height !== H) { c.width = W; c.height = H; }
  const g = c.getContext('2d')!;
  g.clearRect(0, 0, W, H);
  drawGrid(g, W, H, dpr);
  if (xyStyle) {
    if (!drawXy(g, W, H, s, frames, xyStyle, dpr)) waiting(g, W, H, dpr);
    return;
  }

  drawTraces(g, W, H, s, frames, refs, math, zoom, dpr);
  drawMarkers(g, W, H, s, trigX(s, frames[0], zoom), dpr);
  if (math) marker(g, 0, clampY(yAt(H, math.scale, math.offsetDiv)(0), H), colors().math, 'M', 'right', dpr);
  if (!frames.length) waiting(g, W, H, dpr);
  if (cursors !== 'OFF') drawCursors(g, W, H, cur, cursors, dpr);
}

// Bottom up: references (each on its channel's scale whether that channel is on or not), CH1/CH2, MATH.
// io.fetchChannel returns the 10-div screen window (or the whole record when it's shorter), or the zoom's.
function drawTraces(g: CanvasRenderingContext2D, W: number, H: number, s: State['scope'], frames: Frame[], refs: Refs, math: MathTrace | null, zoom: Zoom, dpr: number) {
  const f0 = frames[0], { t0, span } = timeWindow(s, f0, zoom);
  const gaps = zoom && f0?.win ? { ...f0.win, first: 0, end: zoom.samples, start: zoom.start, len: zoom.len } : f0?.win;
  if (gaps && !rolls(s, f0)) recordGaps(g, W, H, gaps, dpr);
  for (const r of refs) if (r) drawTrace(g, W, H, r, yOf(H, s.ch[r.ch]), colors().ch[r.ch], 'ref', t0, span, dpr);
  for (const f of frames) drawTrace(g, W, H, f, yOf(H, s.ch[f.ch]), colors().ch[f.ch], 'live', t0, span, dpr);
  if (math?.frame) drawTrace(g, W, H, math.frame, yAt(H, math.scale, math.offsetDiv), colors().math, 'live', t0, span, dpr);
}

function waiting(g: CanvasRenderingContext2D, W: number, H: number, dpr: number) {
  g.fillStyle = colors().muted;
  g.font = `${13 * dpr}px "Geist Variable", sans-serif`;
  g.textAlign = 'center';
  g.fillText(t('Waiting for a frame…'), W / 2, H / 2 - 12 * dpr);
  g.textAlign = 'start';
}

// A rolling record has no trigger. A stopped one under Roll settings (Auto, Stop after a Single) keeps its
// trigger and is placed by it, as on the device (bench 0.30.0).
const rolls = (s: State['scope'], f: Frame) => isRolling(s) && !triggered(f);

// The time span across the plot: the frame's own window. Roll (Auto, ≥ 200 ms/div) fills from the
// right: a record still shorter than the screen ends at its right edge, at the real timebase, as on the device.
// No frame: time 0 (the trigger) at the trigger point, where a frame would put it (references still show).
// Zoomed: the zoom's window, so a step redraws the frames held at once, until its own read arrives.
export function timeWindow(s: State['scope'], f0: Frame | undefined, zoom: Zoom) {
  const screen = 10 * TIMEBASES[s.tb];
  if (!f0) return { t0: -(s.trig.pos / 100) * screen, span: screen };
  const fspan = f0.xinc * f0.volts.length, w = f0.win;
  if (rolls(s, f0) && fspan < screen) return { t0: f0.xorig + fspan - screen, span: screen };
  const v = zoom ?? w;
  return w && v ? { t0: f0.xorig + (v.start - w.first) * w.interval, span: v.len * w.interval } : { t0: f0.xorig, span: fspan };
}

// The trigger marker's x as a fraction of the plot: TRIG:POS, or zoomed the trigger sample in the window (untriggered:
// at TRIG:POS of the record, as screenWindow places it); null outside the window.
function trigX(s: State['scope'], f0: Frame | undefined, zoom: Zoom) {
  if (!zoom || !f0?.win) return s.trig.pos / 100;
  const w = f0.win, idx = Math.round((w.first * w.interval - f0.xorig) / w.interval);
  const x = ((idx > 0 ? idx : (s.trig.pos / 100) * zoom.samples) - zoom.start) / zoom.len;
  return x >= 0 && x <= 1 ? x : null;
}

// The screen outside the record (a stopped record viewed at a slower timebase), marked as on the device
// (ui/scope/record_edges.cpp): a faint tint, a dashed edge next to the record, the part's name where it fits.
// ponytail: no hatching (the device's diagonals on wide parts).
function recordGaps(g: CanvasRenderingContext2D, W: number, H: number, w: RecordWindow, dpr: number) {
  const x = (k: number) => Math.max(0, Math.min(W, ((k - w.start) / w.len) * W)), a = x(w.first), b = x(w.end);
  if (a <= 0 && b >= W) return;
  const c = colors(), parts: [number, number, string[]][] = b <= 0 || a >= W
    ? [[0, W, [t('OUTSIDE RECORD'), t('OUTSIDE')]]]
    : [[0, a, [t('START OF RECORD'), t('START')]], [b, W, [t('END OF RECORD'), t('END')]]];
  g.font = `${11 * dpr}px "Geist Mono Variable", monospace`;
  g.strokeStyle = c.muted;
  g.lineWidth = dpr;
  g.setLineDash([4 * dpr, 4 * dpr]);
  for (const edge of [a, b]) if (edge > 0 && edge < W) line(g, edge, 0, edge, H);
  g.setLineDash([]);
  for (const [x0, x1, names] of parts) {
    if (x1 - x0 < 1) continue;
    g.globalAlpha = 0.3;
    g.fillStyle = c.grid;
    g.fillRect(x0, 0, x1 - x0, H);
    g.globalAlpha = 1;
    const name = names.find((n) => g.measureText(n).width + 8 * dpr <= x1 - x0);
    g.fillStyle = c.muted;
    if (name) g.fillText(name, (x0 + x1 - g.measureText(name).width) / 2, H / 2 - 6 * dpr);
  }
}

function drawGrid(g: CanvasRenderingContext2D, W: number, H: number, dpr: number) {
  const dx = W / 10, dy = H / 8;
  g.beginPath();
  for (let i = 1; i < 10; i++) { g.moveTo(i * dx, 0); g.lineTo(i * dx, H); }
  for (let i = 1; i < 8; i++) { g.moveTo(0, i * dy); g.lineTo(W, i * dy); }
  strokeGrid(g, dpr);
  // Centre cross and its ticks: one path, one stroke.
  g.strokeStyle = colors().axis;
  g.beginPath();
  g.moveTo(W / 2, 0); g.lineTo(W / 2, H);
  g.moveTo(0, H / 2); g.lineTo(W, H / 2);
  for (let i = 0; i <= 50; i++) { g.moveTo((i * W) / 50, H / 2 - 3 * dpr); g.lineTo((i * W) / 50, H / 2 + 3 * dpr); }
  for (let i = 0; i <= 40; i++) { g.moveTo(W / 2 - 3 * dpr, (i * H) / 40); g.lineTo(W / 2 + 3 * dpr, (i * H) / 40); }
  g.stroke();
}

// Volts → canvas Y on a channel's V/div and position. Unclamped: a line off the edge keeps its slope (the canvas
// clips); markers clamp it themselves.
const yAt = (H: number, vd: number, offsetDiv: number) => {
  const offs = offsetDiv * vd, dy = H / 8;
  return (v: number) => H / 2 - ((v + offs) / vd) * dy;
};
const yOf = (H: number, ch: Channel) => yAt(H, vdiv(ch), ch.offsetDiv);

// Samples wider apart than a pixel (undecimated) are joined by lines: the device's default Linear (its
// Sinc/Spline choice has no SCPI to read). Otherwise min/max of the samples (or PEAK buckets) per pixel column.
// 'ref': a reference waveform, dimmed and dashed so it reads apart from the live trace of the same colour. A live
// trace is read again for each window; a reference keeps its points, so zoomed in past them it is joined too:
// as columns, a PEAK bucket holding an edge would fill its whole width from min to max (owner bench 0.38.0).
function drawTrace(g: CanvasRenderingContext2D, W: number, H: number, f: Frame, Y: (v: number) => number, color: string, style: 'live' | 'ref', t0: number, span: number, dpr: number) {
  const ref = style === 'ref';
  g.strokeStyle = ref ? color + '73' : color; // 45 %: dimmer than the live trace (owner bench 0.38.0)
  g.lineWidth = (ref ? 1 : 1.3) * dpr;
  g.setLineDash(ref ? [4 * dpr, 3 * dpr] : []);
  g.beginPath(); // the first lineTo on an empty path is a moveTo (canvas spec)
  const sparse = (ref || (f.win && f.xinc < 1.5 * f.win.interval)) && (f.xinc / span) * W > 1;
  if (sparse) joined(g, W, f, t0, span, Y);
  else columns(g, W, H, f, t0, span, Y);
  g.stroke();
  g.setLineDash([]);
}

// Points on screen (and one past each edge) joined; a PEAK bucket is a stroke from its min to its max at its centre.
function joined(g: CanvasRenderingContext2D, W: number, f: Frame, t0: number, span: number, Y: (v: number) => number) {
  const n = f.volts.length, x = (i: number) => ((pointTime(f, i) - t0) / span) * W;
  const first = Math.max(0, Math.floor((t0 - f.xorig) / f.xinc) - 1), end = Math.min(n, Math.ceil((t0 + span - f.xorig) / f.xinc) + 1);
  for (let i = first; i < end; i++) {
    if (f.lo && f.hi) { g.lineTo(x(i), Y(f.lo[i])); g.lineTo(x(i), Y(f.hi[i])); }
    else g.lineTo(x(i), Y(f.volts[i]));
  }
}

function columns(g: CanvasRenderingContext2D, W: number, H: number, f: Frame, t0: number, span: number, Y: (v: number) => number) {
  const lo = f.lo ?? f.volts, hi = f.hi ?? f.volts, n = lo.length;
  for (let x = 0; x < W; x++) {
    const i0 = Math.max(0, Math.floor((t0 + (x / W) * span - f.xorig) / f.xinc));
    const i1 = Math.min(n, Math.ceil((t0 + ((x + 1) / W) * span - f.xorig) / f.xinc));
    if (i1 <= 0 || i0 >= n) continue;
    let mn = Infinity, mx = -Infinity;
    for (let i = i0, end = Math.max(i1, i0 + 1); i < end; i++) { if (lo[i] < mn) mn = lo[i]; if (hi[i] > mx) mx = hi[i]; }
    g.lineTo(x, clampY(Y(mn), H));
    g.lineTo(x, clampY(Y(mx), H));
  }
}

// tag: 'T' on the level the trigger decides on (the Edge look); a band's other end is dotted, tagged H
// or L. Dots carry less ink than dashes, so that line is stronger to read alike (owner, bench 0.17.0).
function levelLine(g: CanvasRenderingContext2D, W: number, y: number, color: string, tag: 'T' | 'H' | 'L', dpr: number) {
  const decides = tag === 'T';
  g.strokeStyle = color + (decides ? colors().trigAlpha : 'cc');
  g.setLineDash(decides ? [6 * dpr, 6 * dpr] : [2 * dpr, 3 * dpr]);
  g.lineWidth = decides ? 1 : dpr;
  line(g, 0, y, W, y);
  g.setLineDash([]);
  marker(g, W, y, decides ? color : color + 'cc', tag, 'left', dpr);
}

function drawMarkers(g: CanvasRenderingContext2D, W: number, H: number, s: State['scope'], trig: number | null, dpr: number) {
  s.ch.forEach((ch, i) => {
    if (!ch.on) return;
    const Y = yOf(H, ch);
    const color = colors().ch[i];
    marker(g, 0, clampY(Y(0), H), color, String(i + 1), 'right', dpr);
    if (s.trig.src !== i + 1) return;
    const tg = s.trig;
    if (tg.type === 'VID') return; // a video trigger has no level here
    if (!isBand(tg.type)) return levelLine(g, W, clampY(Y(tg.level), H), color, 'T', dpr);
    const high = decidesHigh(tg);
    levelLine(g, W, clampY(Y(tg.lvHigh), H), color, high ? 'T' : 'H', dpr);
    levelLine(g, W, clampY(Y(tg.lvLow), H), color, high ? 'L' : 'T', dpr);
  });
  if (trig === null) return;
  const xTrig = trig * W;
  g.fillStyle = colors().amber;
  g.beginPath();
  g.moveTo(xTrig - 6 * dpr, 0); g.lineTo(xTrig + 6 * dpr, 0); g.lineTo(xTrig, 8 * dpr);
  g.fill();
}

function drawCursors(g: CanvasRenderingContext2D, W: number, H: number, cur: Cur, mode: CursorMode, dpr: number) {
  g.strokeStyle = g.fillStyle = colors().accent;
  g.lineWidth = 1.5 * dpr;
  g.font = `${11 * dpr}px "Geist Mono Variable", monospace`;
  g.setLineDash([5 * dpr, 4 * dpr]);
  if (hasT(mode)) for (const p of [cur.a, cur.b]) line(g, p * W, 0, p * W, H);
  if (hasV(mode)) for (const p of [cur.ya, cur.yb]) line(g, 0, p * H, W, p * H);
  g.setLineDash([]);
  if (hasT(mode)) { g.fillText('A', cur.a * W + 4 * dpr, 30 * dpr); g.fillText('B', cur.b * W + 4 * dpr, 30 * dpr); }
  if (hasV(mode)) { g.fillText('a', 22 * dpr, cur.ya * H - 4 * dpr); g.fillText('b', 22 * dpr, cur.yb * H - 4 * dpr); }
}

const clampY = (y: number, H: number) => Math.min(H + 2, Math.max(-2, y));

function marker(g: CanvasRenderingContext2D, x: number, y: number, color: string, text: string, dir: 'left' | 'right', dpr: number) {
  const w = 16 * dpr, h = 14 * dpr;
  const x0 = dir === 'right' ? x : x - w;
  g.fillStyle = color;
  g.beginPath();
  if (dir === 'right') { g.moveTo(x0, y - h / 2); g.lineTo(x0 + w - 5 * dpr, y - h / 2); g.lineTo(x0 + w, y); g.lineTo(x0 + w - 5 * dpr, y + h / 2); g.lineTo(x0, y + h / 2); }
  else { g.moveTo(x0 + w, y - h / 2); g.lineTo(x0 + 5 * dpr, y - h / 2); g.lineTo(x0, y); g.lineTo(x0 + 5 * dpr, y + h / 2); g.lineTo(x0 + w, y + h / 2); }
  g.fill();
  g.fillStyle = colors().onChannel;
  g.font = `bold ${10 * dpr}px "Geist Mono Variable", monospace`;
  g.fillText(text, x0 + (dir === 'right' ? 3 : 7) * dpr, y + 3.5 * dpr);
}

function line(g: CanvasRenderingContext2D, x1: number, y1: number, x2: number, y2: number) {
  g.beginPath(); g.moveTo(x1, y1); g.lineTo(x2, y2); g.stroke();
}
