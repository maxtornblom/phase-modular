// The kick of hardstyle is the lead instrument: a hard punch and a tail that is overdriven until it is a note, as long as the beat, in the
// key of the track. Hard Kick makes both, an EQ and a Distortion after it make it scream, and where the chords move a Harmony module
// sends their root to the kick, so the tail plays the bass line.
// Hard techno runs its kick through the same chain, with a short tail that leaves the gap to the rumble.
import type { Genre } from '../genres';
import { createModule } from '../patch';
import type { Rng } from '../rng';
import type { ModuleState, Patch } from '../types';

type Params = ModuleState['params'];
export const isHardstyle = (g: Genre): boolean => (g.family ?? g.id) === 'hardstyle';
export const isHardTechno = (g: Genre): boolean => (g.family ?? g.id) === 'hardtechno';

/** The C a kick is tuned to when notes tell it what to play (they count from C4). */
const C2 = 65.41;
/** The root of the key where the tail sits: 44 to 62 Hz for F to B, the keys this style is written in. */
export const tailPitch = (key: number): number => Math.max(35, Math.round(C2 * Math.pow(2, (key - 12) / 12) * 100) / 100);

/** Hard Kick, set up for a tail that fills the beat. */
export function hardKick(rng: Rng, pitch: number): Params {
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 1000) / 1000;
  return { pitch, punch: R(0.75, 1), ptime: R(0.012, 0.02), decay: R(0.52, 0.72), dist: R(0.8, 1), tailAt: R(0.008, 0.02), tailTone: Math.round(rng.range(3200, 6000)), clip: R(0.5, 0.85), level: 1 };
}

/** Hard Kick for hard techno: overdriven as far, but over before the next beat. */
export function hardTechnoKick(rng: Rng, pitch: number): Params {
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 1000) / 1000;
  return { pitch, punch: R(0.8, 1), ptime: R(0.014, 0.028), decay: R(0.25, 0.4), dist: R(0.75, 0.95), tailAt: R(0.01, 0.025), tailTone: Math.round(rng.range(1500, 3500)), clip: R(0.45, 0.8), level: 1 };
}

export interface KickChain {
  eq: ModuleState;
  drive: ModuleState;
  /** plays the roots of the chords; none when the track stays on one */
  roots?: ModuleState;
}

/** What the kick runs through, and what tunes it. */
export function kickChain(p: Patch, rng: Rng, techno = false): KickChain {
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 100) / 100;
  const mod = (type: ModuleState['type'], params: Params): ModuleState => {
    const m = createModule(type, 0, 0);
    return { ...m, params: { ...m.params, ...params } };
  };
  // the bark: the low mids are pushed up before the overdrive and the bottom held back, so what clips is the middle of the tail
  // (hard techno has no tune in its tail to bring out: it keeps its bottom and barks less)
  const eq = mod('eq', { lowcut: 35, low: techno ? R(-3, 0) : R(-7, -4), mid: techno ? R(5, 8) : R(9, 12), freq: Math.round(rng.range(190, 320)), q: R(0.5, 0.7), high: techno ? R(3, 7) : R(6, 10) });
  const drive = mod('distortion', { mode: rng.pick(['hard', 'hard', 'fuzz', 'tube']), drive: R(0.3, 0.55), tone: Math.round(rng.range(6000, 10000)), mix: 1, level: 0.7 });
  const { progression, barsPerChord } = p.harmony;
  // (hard techno keeps its kick on one low note, whatever the chords do: a root tuned up from C2 has no bottom left)
  if (techno || new Set(progression).size < 2 || progression.length > 8) return { drive, eq };
  const slots = Object.fromEntries(progression.map((d, i) => [`hd${i + 1}`, String(((d % 7) + 7) % 7)]));
  // (a 16th early: the pitch is there before the kick is, and a pickup already belongs to the next chord)
  return { drive, eq, roots: mod('harmony', { hbars: barsPerChord, hlen: progression.length, hpush: 1, hcolor: 'triad', hlead: false, ...slots }) };
}

/** The pitch knob of a kick in this chain. */
export const kickTune = (p: Patch, chain: KickChain): number => (chain.roots ? C2 : tailPitch(p.key));
