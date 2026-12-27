// Movement over 4 to 16 bars, for the styles that stood still: bar after bar as bright as the one before.
//  - wander: one slow modulator (Roamer, Four Hills or Three Moons) moves the filters and colours of several parts, each from an output
//    of its own, so they drift apart and come back; one module where there were several LFOs;
//  - rides: hands on the filter of the bass line through the song's sections. It opens towards each drop, settles after it and closes
//    for the breaks; a 303 gets its resonance and envelope turned with it;
//  - throws: the echo opens for the last beats of a phrase;
//  - sweepChords: the filter of nu disco, closed in the breaks and wide open where the band comes back.
// Everything is an automation lane or a cable: what it does can be seen, moved and switched off in the rack.
import { getGenre, type Genre } from '../genres';
import { isHardstyle } from './hardstyle';
import { alongside, deskOf, voiceOfPart } from '../parts';
import { createModule, estimateHeight, newId } from '../patch';
import type { Rng } from '../rng';
import type { AutoLane, AutoPoint, Cable, ModuleState, ModuleType, Patch, SongPart } from '../types';
import { MOTION_PORT } from './sounds';

/** Styles whose brightness changed least from bar to bar. */
const STILL = ['acid', 'berlin', 'detroit', 'electro', 'trance', 'dnb', 'ukg', 'hardstyle'];
/** Does this style get the slow movement? (The others move as much as they should.) */
export const moves = (g: Genre): boolean => STILL.includes(g.family ?? g.id);

const r2 = (n: number) => Math.round(n * 100) / 100;
const r3 = (n: number) => Math.round(n * 1000) / 1000;
const clamp = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v));
const num = (m: ModuleState, k: string, d: number) => (typeof m.params[k] === 'number' ? (m.params[k] as number) : d);

/** What a slow modulator may move, the ones that matter most first. */
const ORDER: ModuleType[] = ['howl', 'foldpair', 'waveshelf', 'gargle', 'acid', 'chimebox', 'swarm', 'lead', 'pad', 'bass', 'lowpass', 'drone'];

/** One slow modulator for up to three parts. */
export function wander(p: Patch, rng: Rng): Patch {
  const fed = new Set(p.cables.filter((c) => c.to.port === 'cut' || Object.values(MOTION_PORT).includes(c.to.port)).map((c) => c.to.module));
  const along = alongside(p);
  const inTune = isHardstyle(getGenre(p.genre)); // (what moves a Swarm is its detune: not under an anthem)
  const targets = p.modules
    .flatMap((m) => {
      if (m.rack === 'master' || m.locked || (m.type === 'swarm' && inTune) || fed.has(m.id) || !ORDER.includes(m.type) || deskOf(p, m)) return [];
      const port = along.has(m.id) ? MOTION_PORT[m.type] : ['lead', 'pad', 'bass', 'lowpass', 'drone', 'acid'].includes(m.type) ? 'cut' : undefined;
      return port ? [{ m, port }] : [];
    })
    .sort((a, b) => ORDER.indexOf(a.m.type) - ORDER.indexOf(b.m.type))
    .slice(0, 3);
  if (!targets.length) return p;
  const kind = rng.pick(['roamer', 'roamer', 'fourhills', 'threemoons'] as const);
  const y = Math.max(40, ...p.modules.filter((m) => m.x < 200 && m.rack !== 'master').map((m) => m.y + estimateHeight(m.type) + 30));
  const base = createModule(kind, 40, y);
  // around eight bars for a cycle of the hills; the roamer turns a corner every two to four bars
  const params: ModuleState['params'] =
    kind === 'roamer' ? { roam: r2(rng.range(0.36, 0.44)), depth: r2(rng.range(0.5, 0.75)), steps: r2(rng.range(0, 0.25)) }
    : kind === 'fourhills' ? { run: 'cycle', family: 'phase', hrate: r3(p.bpm / 240 / rng.pick([8, 8, 6, 12])), lean: r2(rng.range(0.4, 0.85)), bend: r2(rng.range(0.35, 0.6)), soft: 0.4, apart: r2(rng.range(0.5, 1)), depth: r2(rng.range(0.5, 0.75)) }
    : { speed: r2(rng.range(0.24, 0.34)), chaos: r2(rng.range(0.2, 0.5)), depth: r2(rng.range(0.4, 0.6)) };
  const mod: ModuleState = { ...base, ...(targets[0].m.rack ? { rack: targets[0].m.rack } : {}), params: { ...base.params, ...params } };
  const outs = { roamer: ['out', 'b', 'c'], fourhills: ['out', 'b', 'c'], threemoons: ['out', 'x2', 'y1'] }[kind];
  const cables: Cable[] = targets.map((t, i) => ({ id: newId('c'), from: { module: mod.id, port: outs[i] }, to: { module: t.m.id, port: t.port } }));
  return { ...p, modules: [...p.modules, mod], cables: [...p.cables, ...cables] };
}

/** The sections as a listener counts them: a fill and a second half belong to what they end. */
interface Span {
  at: number;
  bars: number;
  name: string;
}
function spans(parts: SongPart[]): Span[] {
  const out: Span[] = [];
  let at = 0;
  for (const part of parts) {
    const last = out[out.length - 1];
    if (last && (part.name === 'Fill' || part.name === `${last.name} +`)) last.bars += part.bars;
    else out.push({ at, bars: part.bars, name: part.name });
    at += part.bars;
  }
  return out;
}

const TICK = 1 / 16;
/** How far open (-1 to 1) a hand holds the filter through a section, as [part of the section, how far] points. */
function gesture(s: Span, next: Span | undefined, rng: Rng): [number, number][] {
  const up = !!next && /Drop|Full/.test(next.name);
  if (/Drop|Full/.test(s.name)) return s.bars > 8 ? [[0, 0.7], [0.3, rng.range(-0.3, 0)], [0.5, -0.6], [0.8, 0.5], [1, 0.8]] : rng.chance(0.5) ? [[0, 0.6], [0.45, -0.5], [1, 0.6]] : [[0, 0.2], [0.6, 0.8], [1, -0.2]];
  if (up) return [[0, -0.8], [0.5, rng.range(-0.6, -0.2)], [1, 1]];
  return [[0, 0], [0.5, -0.7], [1, rng.range(-0.5, 0)]];
}

/** Which knob makes a bass brighter, how far it goes each way (octaves for a cutoff), and where it stops. */
type Ride = { param: string; by: number; min: number; max: number; octaves?: true };
const RIDES: Partial<Record<ModuleType, Ride[]>> = {
  acid: [{ param: 'cutoff', by: 1.1, min: 160, max: 2600, octaves: true }, { param: 'res', by: 2.5, min: 3, max: 14 }, { param: 'envAmt', by: 0.2, min: 0.2, max: 0.95 }],
  bass: [{ param: 'cutoff', by: 0.8, min: 140, max: 3600, octaves: true }],
  howl: [{ param: 'cutoff', by: 0.8, min: 200, max: 5000, octaves: true }],
  foldpair: [{ param: 'foldamt', by: 0.22, min: 0, max: 0.75 }, { param: 'fmamt', by: 0.12, min: 0, max: 0.6 }],
  gargle: [{ param: 'dark', by: -0.16, min: 0, max: 0.5 }],
  distortion: [{ param: 'tone', by: 0.75, min: 700, max: 8000, octaves: true }],
  chimebox: [{ param: 'bright', by: 0.2, min: 0.15, max: 0.9 }],
};

function lane(m: ModuleState, r: Ride, plan: [number, number][]): AutoLane {
  const base = num(m, r.param, r.min);
  const at = (x: number) => {
    const v = clamp(r.octaves ? base * Math.pow(2, x * r.by) : base + x * r.by, Math.min(r.min, base), Math.max(r.max, base));
    return r.octaves ? Math.round(v) : r3(v);
  };
  const points: AutoPoint[] = [];
  plan.forEach(([bar, x], i) => {
    const was = plan[i - 1];
    // (a line through the middle of an octave: the ear hears even steps, the knob counts hertz)
    if (was && r.octaves && bar - was[0] > 1) points.push({ bar: r3((bar + was[0]) / 2), v: at((x + was[1]) / 2) });
    points.push({ bar, v: at(x) });
  });
  return { id: newId('auto'), module: m.id, param: r.param, points };
}

export function rides(p: Patch, fresh: (m: ModuleState) => boolean, rng: Rng): Patch {
  if (!p.song.enabled) return p;
  const taken = new Set((p.song.automation ?? []).map((l) => l.module + l.param));
  const list = spans(p.song.parts);
  const plan = (r: Rng) => list.flatMap((s, i) => gesture(s, list[(i + 1) % list.length], r).map(([t, x]): [number, number] => [t === 1 ? s.at + s.bars - TICK : s.at + Math.round(t * s.bars), x]));
  const lanes: AutoLane[] = [];
  const own = p.modules.filter((m) => m.rack !== 'master' && fresh(m));
  const along = alongside(p);
  const bass = own.find((m) => m.type === 'bass');
  const voices = bass && deskOf(p, bass) ? voiceOfPart(p, bass) : new Set<string>();
  const heard = (m: ModuleState) => m.type !== 'distortion' || voices.has(m.id);
  const line = own.find((m) => RIDES[m.type] && heard(m) && (bass && voices.size ? voices.has(m.id) && m !== bass : m === bass || (m.type === 'acid' && !along.has(m.id))));
  if (line) {
    const way = plan(rng);
    for (const r of RIDES[line.type]!) if (!taken.has(line.id + r.param)) lanes.push(lane(line, r, way));
  }
  // the overdrive on a growl, and the one on a break, open and close like the filter of a sampler
  for (const dirt of own.filter((m) => m.type === 'distortion' && m !== line && (voices.has(m.id) || playsBreak(p, m)))) lanes.push(...RIDES.distortion!.map((r) => lane(dirt, r, plan(rng))));
  // the hats ring longer towards the top of a phrase
  const hat = own.find((m) => m.type === 'drums' || (m.type === 'metal' && m.params.metalMode === 'closed'));
  if (hat) {
    const param = hat.type === 'drums' ? 'hatDecay' : 'decay';
    if (!taken.has(hat.id + param)) lanes.push(lane(hat, { param, by: 0.14, min: 0.06, max: 0.6 }, plan(rng)));
  }
  lanes.push(...throws(p, own, list, rng));
  return lanes.length ? { ...p, song: { ...p.song, automation: [...(p.song.automation ?? []), ...lanes] } } : p;
}

/** A hand on the low pass behind the chords, through the whole song. */
export function sweepChords(p: Patch, fresh: (m: ModuleState) => boolean, rng: Rng): Patch {
  if (!p.song.enabled) return p;
  const pads = new Set(p.modules.filter((m) => m.type === 'pad' && m.rack !== 'master').map((m) => m.id));
  const behind = (id: string, hops = 0): boolean => hops < 4 && p.cables.some((c) => c.to.module === id && c.to.port === 'in' && (pads.has(c.from.module) || behind(c.from.module, hops + 1)));
  const filter = p.modules.find((m) => m.type === 'lowpass' && fresh(m) && m.rack !== 'master' && behind(m.id));
  if (!filter || (p.song.automation ?? []).some((l) => l.module === filter.id && l.param === 'cutoff')) return p;
  const list = spans(p.song.parts);
  const way = list.flatMap((s, i) => gesture(s, list[(i + 1) % list.length], rng).map(([t, x]): [number, number] => [t === 1 ? s.at + s.bars - TICK : s.at + Math.round(t * s.bars), x]));
  return { ...p, song: { ...p.song, automation: [...(p.song.automation ?? []), lane(filter, { param: 'cutoff', by: 2, min: 300, max: 9000, octaves: true }, way)] } };
}

/** Is this the overdrive a second drummer plays into (generate/breaks.ts)? */
function playsBreak(p: Patch, m: ModuleState): boolean {
  return p.cables.filter((c) => c.to.module === m.id && p.modules.find((x) => x.id === c.from.module)?.type === 'asnare').length === 2;
}

/** The last two beats of every eight bars go into the echo: the mix of one that sits in the line, or what is sent to one beside it. */
function throws(p: Patch, own: ModuleState[], list: Span[], rng: Rng): AutoLane[] {
  const echo = own.find((m) => m.type === 'delay' && num(m, 'mix', 1) < 0.95);
  const send = own.find((m) => m.type === 'vca' && p.cables.some((c) => c.from.module === m.id && p.modules.find((x) => x.id === c.to.module)?.type === 'delay'));
  const at = echo ?? send;
  if (!at) return [];
  const param = at.type === 'vca' ? 'level' : 'mix';
  const base = num(at, param, 0.3);
  const high = r2(Math.min(at.type === 'vca' ? 0.8 : 0.62, base * 2 + 0.08));
  const beats = rng.pick([1, 2, 2]);
  const points: AutoPoint[] = [{ bar: 0, v: base, hold: true }];
  for (const s of list) for (let b = Math.min(8, s.bars); b <= s.bars; b += 8) points.push({ bar: s.at + b - beats / 4, v: high, hold: true }, { bar: s.at + b, v: base, hold: true });
  return [{ id: newId('auto'), module: at.id, param, points }];
}
