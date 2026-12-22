// Knob automation: lanes of (bar, value) points over the song's timeline. Pure helpers shared by the store actions,
// the engine patch and the UI.
import { newId } from './patch';
import { SPECS } from './moduleSpecs';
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
export function normalizeAutomation(raw: unknown, types: ReadonlyMap<string, ModuleType>): AutoLane[] | undefined {
  if (!Array.isArray(raw)) return undefined;
  const lanes: AutoLane[] = [];
  const seen = new Set<string>();
  const ids = new Set<string>();
  for (const rl of raw as unknown[]) {
    try {
      if (typeof rl !== 'object' || rl === null) continue;
      const o = rl as Record<string, unknown>;
      if (typeof o.module !== 'string' || typeof o.param !== 'string') continue;
      const type = types.get(o.module);
      const range = type && paramRange(type, o.param);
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
