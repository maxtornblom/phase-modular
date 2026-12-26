// Variation scenes for the engine. A scene is the rack with some track modules swapped for variants (or for a
// blend of two). Song parts name the scene they start in and, for glides, a ramp of blended scenes (one per
// beat) so the engine only has to swap prepared graphs on step boundaries.
import type { Development, ModuleState, ParamValue, Patch, Pattern, SongPart, Variant } from '../core/types';
import { develop } from '../core/generate/develop';
import type { EngineModuleState } from './protocol';

export interface EngineScene {
  modules: EngineModuleState[];
}
export interface EnginePartScenes {
  scene: number;
  ramp?: { step: number; scene: number }[];
}

/** Modules that variants and scenes apply to (the song-gated tracks). */
export const VARIANT_TYPES = ['drums', 'bass', 'lead', 'pad'] as const;
export const isVariantModule = (m: ModuleState): boolean => (VARIANT_TYPES as readonly string[]).includes(m.type);

/** Modules a scene can swap: the tracks with a level, and the sequencers whose sections play other patterns. */
const SCENE_TYPES: readonly string[] = [...VARIANT_TYPES, 'drumseq', 'acidseq', 'chordarp'];

const MAX_SCENES = 400;
/** One glide step per beat (4 sixteenths). */
const STEP = 4;

type State = ({ kind: 'base' } | { kind: 'variant'; id: string } | { kind: 'blend'; from: string | null; to: string | null; t: number }) & { gain?: number };

const keyOfState = (s: State): string => (s.kind === 'base' ? '' : s.kind === 'variant' ? `v:${s.id}` : `b:${s.from ?? ''}>${s.to ?? ''}@${s.t.toFixed(4)}`) + (s.gain !== undefined ? `*${s.gain.toFixed(3)}` : '');

/** Level of each track kind when its `level` knob was never touched (the engine's defaults). */
const DEFAULT_LEVEL: Record<string, number> = { drums: 0.85, bass: 0.8, lead: 0.55, pad: 0.45 };

/** Gain of a fade at `t` (0..1 of the way through): in rises 0 -> 1, out falls 1 -> 0. */
export function fadeGain(dir: 'in' | 'out', curve: 'linear' | 'slow' | 'fast', t: number): number {
  const u = Math.min(1, Math.max(0, dir === 'in' ? t : 1 - t));
  return curve === 'slow' ? u * u : curve === 'fast' ? 1 - (1 - u) * (1 - u) : u;
}

function resolve(from: string | null, to: string | null, t: number): State {
  if (t <= 0) return from ? { kind: 'variant', id: from } : { kind: 'base' };
  if (t >= 1) return to ? { kind: 'variant', id: to } : { kind: 'base' };
  return { kind: 'blend', from, to, t };
}

/** A developed pattern is the same as long as its two inputs are (both are replaced, never changed in place), and it is asked for at every
 *  step of any knob: the last ones are kept. (A plain list: Qt's JavaScript engine crashes on a WeakMap when it collects garbage.) */
const KEEP = 64;
let known: { of: Pattern; by: Development; is: Pattern | undefined }[] = [];
function developed(m: ModuleState, by: Development): Pattern | undefined {
  if (!m.pattern) return undefined;
  const had = known.find((k) => k.by === by && k.of === m.pattern);
  if (had) return had.is;
  const is = develop(m.pattern, m.type, by);
  known = [{ of: m.pattern, by, is }, ...known.slice(0, KEEP - 1)];
  return is;
}

const baseOf = (m: ModuleState): Variant => ({ id: '', name: '', params: m.params, pattern: m.pattern });
function variantOf(m: ModuleState, id: string | null): Variant {
  const v = id ? (m.variants ?? []).find((x) => x.id === id) : undefined;
  if (!v) return baseOf(m);
  return v.from ? { ...v, params: { ...m.params, ...v.params }, pattern: developed(m, v.from) } : v;
}

/** Numbers blend linearly; everything else (choices, switches, patterns) switches at the midpoint. */
export function blendVariants(a: Variant, b: Variant, t: number): { params: Record<string, ParamValue>; pattern?: Variant['pattern'] } {
  const params: Record<string, ParamValue> = {};
  for (const k of new Set([...Object.keys(a.params), ...Object.keys(b.params)])) {
    const x = a.params[k];
    const y = b.params[k];
    params[k] = typeof x === 'number' && typeof y === 'number' ? x + (y - x) * t : (t >= 0.5 ? y ?? x : x ?? y) as ParamValue;
  }
  return { params, pattern: t >= 0.5 ? b.pattern : a.pattern };
}

function stateModule(m: ModuleState, s: State): EngineModuleState {
  const { params: raw, pattern } = s.kind === 'base' ? baseOf(m) : s.kind === 'variant' ? variantOf(m, s.id) : blendVariants(variantOf(m, s.from), variantOf(m, s.to), s.t);
  const params = s.gain === undefined ? raw : { ...raw, level: Number(raw.level ?? DEFAULT_LEVEL[m.type] ?? 0.8) * s.gain };
  return { id: m.id, type: m.type, params, ...(pattern ? { pattern } : {}) };
}

export interface BuiltScenes {
  scenes: EngineScene[];
  parts: Map<string, EnginePartScenes>;
}

/** Scenes (index 1..) and per-part scene info for a patch; empty when nothing uses variants. */
export function buildScenes(p: Patch): BuiltScenes {
  const out: BuiltScenes = { scenes: [], parts: new Map() };
  if (!p.song.enabled || !p.song.parts.some((x) => x.variants || x.glides || x.fades)) return out;
  const mods = new Map(p.modules.filter((m) => SCENE_TYPES.includes(m.type)).map((m) => [m.id, m]));
  const index = new Map<string, number>();

  const sceneFor = (states: Map<string, State>): number => {
    const live = [...states].filter(([id, s]) => mods.has(id) && (s.kind !== 'base' || s.gain !== undefined)).sort(([a], [b]) => (a < b ? -1 : 1));
    if (!live.length) return 0;
    const key = live.map(([id, s]) => `${id}=${keyOfState(s)}`).join(';');
    const known = index.get(key);
    if (known !== undefined) return known;
    if (out.scenes.length >= MAX_SCENES) return 0;
    out.scenes.push({ modules: live.map(([id, s]) => stateModule(mods.get(id)!, s)) });
    index.set(key, out.scenes.length);
    return out.scenes.length;
  };

  for (const part of p.song.parts) {
    const at = (blendIndex: number | null): Map<string, State> => {
      const states = new Map<string, State>();
      for (const [id, v] of Object.entries(part.variants ?? {})) states.set(id, { kind: 'variant', id: v });
      for (const [id, g] of Object.entries(part.glides ?? {})) {
        const to = part.variants?.[id] ?? null;
        const i = blendIndex ?? 0;
        states.set(id, resolve(g.from, to, (g.offset * STEP + i + 1) / (g.total * STEP)));
      }
      for (const [id, fd] of Object.entries(part.fades ?? {})) {
        if (!mods.has(id) || !isVariantModule(mods.get(id)!)) continue; // (a sequencer has no level to fade)
        const gain = fadeGain(fd.dir, fd.curve, (fd.offset * STEP + (blendIndex ?? 0) + 1) / (fd.total * STEP));
        const was: State = states.get(id) ?? { kind: 'base' };
        states.set(id, gain >= 0.999 ? was : { ...was, gain: Math.round(gain * 1000) / 1000 });
      }
      return states;
    };
    const info: EnginePartScenes = { scene: sceneFor(at(0)) };
    if ((part.glides && Object.keys(part.glides).length) || (part.fades && Object.keys(part.fades).length)) {
      info.ramp = [];
      for (let i = 0; i < part.bars * STEP; i++) info.ramp.push({ step: i * STEP, scene: sceneFor(at(i)) });
    }
    out.parts.set(part.id, info);
  }
  return out;
}

export const partWithScenes = (part: SongPart, info: EnginePartScenes | undefined): SongPart & Partial<EnginePartScenes> => {
  const { variants: _v, glides: _g, fades: _f, ...rest } = part;
  return info ? { ...rest, ...info } : rest;
};
