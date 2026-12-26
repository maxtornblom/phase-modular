// Knob automation: lanes of (bar, value) points over the song's timeline. Pure helpers shared by the store actions,
// the engine patch and the UI.
import { newId } from './patch';
import { SPECS } from './moduleSpecs';
import { FX, MASTER, REST, channelOf, stripKnobs, type StripKnob } from './strips';
import type { AutoLane, AutoPoint, ModuleType } from './types';

export const MAX_AUTO_POINTS = 1024;
export const MAX_AUTO_BAR = 4096;
const STEPS_PER_BAR = 16;

/** The numeric knob `param` of a module type, or undefined when it is not an automatable knob. */
export function automatableParam(type: ModuleType | undefined, param: string) {
  const spec = type ? SPECS[type] : undefined;
  const d = spec?.params.find((x) => x.id === param);
  return d && d.kind === 'knob' && typeof d.def === 'number' && Number.isFinite(d.min ?? 0) && Number.isFinite(d.max ?? 1) ? d : undefined;
}

/** The same for whatever a lane can turn: a knob of a module (`type`), or one of a mixer channel (`strip:<channel>`, core/strips.ts). */
export function autoKnob(module: string, type: ModuleType | undefined, param: string): StripKnob | undefined {
  const ch = channelOf(module);
  if (ch !== null) return stripKnobs(ch).find((k) => k.id === param);
  const d = automatableParam(type, param);
  return d && { id: d.id, label: d.label, def: d.def as number, min: d.min ?? 0, max: d.max ?? 1, ...(d.curve === 'exp' ? { curve: 'exp' as const } : {}) };
}

export function paramRange(type: ModuleType, param: string): { min: number; max: number } | null {
  const d = automatableParam(type, param);
  return d ? { min: d.min ?? 0, max: d.max ?? 1 } : null;
}

/** Clamp, sort, drop non-finite points and duplicate bars (the later one wins), cap at MAX_AUTO_POINTS. Valid input is returned structurally unchanged. */
export function cleanPoints(raw: unknown, min: number, max: number): AutoPoint[] {
  if (!Array.isArray(raw)) return [];
  const pts: AutoPoint[] = [];
  for (const rp of raw as unknown[]) {
    if (typeof rp !== 'object' || rp === null) continue;
    const o = rp as Record<string, unknown>;
    const bar = Number(o.bar);
    const v = Number(o.v);
    if (typeof o.bar === 'object' || typeof o.v === 'object' || !Number.isFinite(bar) || !Number.isFinite(v) || bar < 0) continue;
    pts.push({ bar: Math.min(MAX_AUTO_BAR, bar), v: Math.min(max, Math.max(min, v)), ...(o.hold === true ? { hold: true as const } : {}) });
  }
  pts.sort((a, b) => a.bar - b.bar); // stable: of equal bars the later input comes later
  const out: AutoPoint[] = [];
  for (const p of pts) {
    if (out.length && out[out.length - 1].bar === p.bar) out[out.length - 1] = p;
    else out.push(p);
  }
  return out.slice(0, MAX_AUTO_POINTS);
}

/** Never throws. One lane per (module, param); lanes of unknown modules / non-knob params are dropped. */
export function normalizeAutomation(raw: unknown, types: ReadonlyMap<string, ModuleType>, there: ReadonlySet<string> = new Set(types.keys())): AutoLane[] | undefined {
  if (!Array.isArray(raw)) return undefined;
  const lanes: AutoLane[] = [];
  const seen = new Set<string>();
  const ids = new Set<string>();
  for (const rl of raw as unknown[]) {
    try {
      if (typeof rl !== 'object' || rl === null) continue;
      const o = rl as Record<string, unknown>;
      if (typeof o.module !== 'string' || typeof o.param !== 'string') continue;
      const ch = channelOf(o.module);
      if (ch !== null && ch !== FX && ch !== MASTER && ch !== REST && !there.has(ch)) continue;
      const range = autoKnob(o.module, types.get(o.module), o.param);
      if (!range) continue;
      const key = `${o.module}\u0000${o.param}`;
      if (seen.has(key)) continue;
      seen.add(key);
      let id = typeof o.id === 'string' && o.id ? o.id : newId('auto');
      if (ids.has(id)) id = newId('auto');
      ids.add(id);
      lanes.push({ id, module: o.module, param: o.param, points: cleanPoints(o.points, range.min, range.max), ...(o.collapsed === true ? { collapsed: true as const } : {}) });
    } catch {
      /* skip a malformed lane */
    }
  }
  return lanes.length ? lanes : undefined;
}

/** Value of the lane at `songStep` (16ths from the song start): linear between points, or held when the earlier point has `hold`; flat before the first / after the last. null for a lane without points. */
export function automationValueAt(lane: Pick<AutoLane, 'points'>, songStep: number): number | null {
  const pts = lane.points;
  if (!pts.length) return null;
  const bar = songStep / STEPS_PER_BAR;
  if (bar <= pts[0].bar) return pts[0].v;
  const last = pts[pts.length - 1];
  if (bar >= last.bar) return last.v;
  let lo = 0;
  let hi = pts.length - 1; // pts[lo].bar <= bar < pts[hi].bar
  while (hi - lo > 1) {
    const mid = (lo + hi) >> 1;
    if (pts[mid].bar <= bar) lo = mid;
    else hi = mid;
  }
  const a = pts[lo];
  const b = pts[hi];
  if (a.hold) return a.v;
  return a.v + ((b.v - a.v) * (bar - a.bar)) / (b.bar - a.bar);
}

/** The lane as played over the loop [start, start+len) bars: shifted to 0, with boundary values added as points. */
export function cutLaneToLoop(lane: AutoLane, start: number, len: number): AutoLane {
  if (!lane.points.length) return lane;
  const end = start + len;
  const first = lane.points.filter((p) => p.bar <= start).pop();
  const v0 = automationValueAt(lane, start * STEPS_PER_BAR) as number;
  const v1 = automationValueAt(lane, end * STEPS_PER_BAR) as number;
  const points: AutoPoint[] = [{ bar: 0, v: v0, ...(first?.hold ? { hold: true as const } : {}) }];
  for (const p of lane.points) if (p.bar > start && p.bar < end) points.push({ ...p, bar: p.bar - start });
  points.push({ bar: len, v: v1 });
  return { ...lane, points };
}

/** A clip region moved (or with `copy` duplicated) from bar `start` to bar `to`, `len` bars long. */
export interface ClipShift {
  start: number;
  len: number;
  to: number;
  copy: boolean;
}

const EDGE = 1 / 64; // bars: how close to a region edge the boundary points sit

/** Whether the curve is the same without `p`, which sits between `a` and `b` (undefined at the ends of the lane). */
function redundant(a: AutoPoint | undefined, p: AutoPoint, b: AutoPoint | undefined): boolean {
  const same = (x: number, y: number) => Math.abs(x - y) < 1e-9;
  if (!a) return !!b && same(b.v, p.v);
  if (!b) return same(a.v, p.v);
  if (a.hold) return same(a.v, p.v) && (!!p.hold || same(b.v, p.v));
  if (p.hold) return same(a.v, p.v) && same(b.v, p.v);
  return same(p.v, a.v + ((b.v - a.v) * (p.bar - a.bar)) / (b.bar - a.bar));
}

/** The lane after clips moved over it: each region's points go with it ([start, start+len): a point on the end belongs to what follows) and
 *  replace those at the target; boundary points keep the moved region and its neighbours sounding as before. All regions are read from the lane
 *  as it was, so overlapping and group moves are safe. The same object when nothing changes or the result would not fit a lane. */
export function moveClipPoints(lane: AutoLane, moves: readonly ClipShift[]): AutoLane {
  const pts = lane.points;
  // Clips that touch and travel together are one region.
  const blocks: ClipShift[] = [];
  for (const m of [...moves].sort((a, b) => a.start - b.start)) {
    if (m.to === m.start || !(m.len > 0)) continue;
    const last = blocks[blocks.length - 1];
    if (last && last.start + last.len === m.start && last.to + last.len === m.to && last.copy === m.copy) last.len += m.len;
    else blocks.push({ ...m });
  }
  const within = (from: number, len: number) => (p: AutoPoint) => p.bar >= from && p.bar < from + len;
  const live = blocks.filter((m) => pts.some(within(m.start, m.len)) || pts.some(within(m.to, m.len)));
  if (!live.length) return lane;

  const added = new Set<AutoPoint>(); // boundary points: dropped again where the curve does not need them
  const sample = (at: number, bar: number): AutoPoint => {
    const hold = pts.filter((p) => p.bar <= at).pop()?.hold;
    const p: AutoPoint = { bar, v: automationValueAt(lane, at * STEPS_PER_BAR) as number, ...(hold ? { hold: true as const } : {}) };
    added.add(p);
    return p;
  };

  const cleared = live.flatMap((m) => [{ from: m.to, end: m.to + m.len }, ...(m.copy ? [] : [{ from: m.start, end: m.start + m.len }])]);
  const inCleared = (bar: number) => cleared.some((r) => bar >= r.from && bar < r.end);
  const out = pts.filter((p) => !inCleared(p.bar));
  for (const m of live) {
    const end = m.start + m.len;
    const src = pts.filter(within(m.start, m.len));
    if (src[0]?.bar !== m.start) out.push(sample(m.start, m.to));
    for (const p of src) out.push({ ...p, bar: p.bar - m.start + m.to });
    if (!src.some((p) => p.bar >= end - EDGE)) out.push(sample(end - EDGE, m.to + m.len - EDGE));
  }
  // Anchors just outside what was cleared, at the values the lane had there.
  for (const r of cleared) {
    for (const bar of [r.from - EDGE, r.end]) {
      if (bar >= 0 && !inCleared(bar) && !out.some((p) => p.bar === bar)) out.push(sample(bar, bar));
    }
  }
  out.sort((a, b) => a.bar - b.bar);
  for (let i = 0; i < out.length; ) {
    if (added.has(out[i]) && redundant(out[i - 1], out[i], out[i + 1])) out.splice(i, 1), (i = Math.max(0, i - 1));
    else i++;
  }
  if (out.length > MAX_AUTO_POINTS || out[out.length - 1].bar > MAX_AUTO_BAR) return lane;
  const unchanged = out.length === pts.length && out.every((p, i) => p.bar === pts[i].bar && p.v === pts[i].v && !p.hold === !pts[i].hold);
  return unchanged ? lane : { ...lane, points: out };
}

/** A stretch of a lane for putting lanes together again: its points from bar `from` up to `to` (absent = to the end), counted from 0. */
export interface LaneCut {
  from: number;
  to?: number;
  /** instead of a stretch: `gap` bars that stay at the value the lane has at `from` */
  gap?: number;
}

/** The lane rebuilt from stretches of itself, one after the other (bars inserted, taken out or repeated). Every seam gets boundary points, so each
 *  stretch sounds as it did; those the curve does not need are left out again. */
export function spliceLane(lane: AutoLane, cuts: readonly LaneCut[]): AutoLane {
  const pts = lane.points;
  if (!pts.length) return lane;
  const added = new Set<AutoPoint>();
  const out: AutoPoint[] = [];
  const pin = (at: number, bar: number, flat = false) => {
    const hold = !flat && pts.filter((p) => p.bar <= at).pop()?.hold;
    const p: AutoPoint = { bar, v: automationValueAt(lane, at * STEPS_PER_BAR) as number, ...(hold ? { hold: true as const } : {}) };
    added.add(p);
    out.push(p);
  };
  let at = 0;
  for (const c of cuts) {
    if (c.gap !== undefined) {
      if (c.gap <= 0) continue;
      pin(c.from, at, true);
      pin(c.from, at + c.gap - EDGE, true);
      at += c.gap;
      continue;
    }
    const to = c.to ?? Infinity;
    if (to <= c.from) continue;
    const src = pts.filter((p) => p.bar >= c.from && p.bar < to);
    if (src[0]?.bar !== c.from) pin(c.from, at);
    for (const p of src) out.push({ ...p, bar: p.bar - c.from + at });
    if (to === Infinity) break;
    if (!src.some((p) => p.bar >= to - EDGE)) pin(to - EDGE, at + to - EDGE - c.from);
    at += to - c.from;
  }
  for (let i = 0; i < out.length; ) {
    if (added.has(out[i]) && redundant(out[i - 1], out[i], out[i + 1])) out.splice(i, 1), (i = Math.max(0, i - 1));
    else i++;
  }
  // a lane that would overflow loses its boundary points before it loses the user's
  const fits = out.length <= MAX_AUTO_POINTS ? out : out.filter((p) => !added.has(p));
  return { ...lane, points: cleanPoints(fits, -Infinity, Infinity) };
}

/** Where a value sits on the knob's travel, 0..1 (exp knobs: by ratio), as the lane is drawn. */
export function autoNorm(v: number, min: number, max: number, exp: boolean): number {
  const n = exp && min > 0 ? Math.log(Math.max(v, min) / min) / Math.log(max / min) : (v - min) / (max - min);
  return Number.isFinite(n) ? Math.min(1, Math.max(0, n)) : 0;
}

/** Fewer points for the same curve: drops those the line between their neighbours passes within `tol` (of the knob's travel). Hold points stay. */
export function thinPoints(pts: AutoPoint[], min: number, max: number, exp: boolean, tol = 0.012): AutoPoint[] {
  if (pts.length < 3) return pts;
  const keep = new Set<number>([0, pts.length - 1]);
  pts.forEach((p, i) => p.hold && (keep.add(i), i + 1 < pts.length && keep.add(i + 1)));
  const stack: [number, number][] = [];
  const fixed = [...keep].sort((a, b) => a - b);
  for (let i = 0; i + 1 < fixed.length; i++) stack.push([fixed[i], fixed[i + 1]]);
  while (stack.length) {
    const [a, b] = stack.pop()!;
    let worst = tol;
    let at = -1;
    for (let i = a + 1; i < b; i++) {
      const line = pts[a].v + ((pts[b].v - pts[a].v) * (pts[i].bar - pts[a].bar)) / (pts[b].bar - pts[a].bar);
      const d = Math.abs(autoNorm(pts[i].v, min, max, exp) - autoNorm(line, min, max, exp));
      if (d > worst) (worst = d), (at = i);
    }
    if (at < 0) continue;
    keep.add(at);
    stack.push([a, at], [at, b]);
  }
  return pts.filter((_, i) => keep.has(i));
}

/** The points after a freehand stroke (one point per 1/16 bar): what lay under it is replaced, thinned, and the curve on both sides stays as it was. */
export function drawPoints(old: AutoPoint[], stroke: AutoPoint[], min: number, max: number, exp: boolean): AutoPoint[] {
  const line = cleanPoints(stroke, min, max);
  if (!line.length) return old;
  const from = line[0].bar;
  const to = line[line.length - 1].bar;
  const drawn = thinPoints(line, min, max, exp);
  if (!old.length) return drawn;
  const lane = { points: old };
  const added = new Set<AutoPoint>();
  const side = (bar: number): AutoPoint[] => {
    if (bar < 0 || old.some((p) => p.bar === bar)) return [];
    const hold = old.filter((p) => p.bar <= bar).pop()?.hold;
    const p: AutoPoint = { bar, v: automationValueAt(lane, bar * STEPS_PER_BAR) as number, ...(hold ? { hold: true as const } : {}) };
    added.add(p);
    return [p];
  };
  const out = [...old.filter((p) => p.bar < from), ...side(from - EDGE), ...drawn, ...side(to + EDGE), ...old.filter((p) => p.bar > to)].sort((a, b) => a.bar - b.bar);
  return out.length > MAX_AUTO_POINTS ? old : out.filter((p, i) => !added.has(p) || !redundant(out[i - 1], p, out[i + 1]));
}
