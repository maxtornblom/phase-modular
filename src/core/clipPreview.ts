// What a clip in the Arrange view shows of the part it plays: the hits or notes of its pattern, from the part itself or one of its variations.
import { SPECS } from './moduleSpecs';
import { chordDegrees, degreeToMidi, scaleLength } from './theory';
import { develop } from './generate/develop';
import { chordRootAt, stepFires } from './semantics';
import { DRUM_LANES, type ModuleState, type Patch } from './types';

/** `notes` are [step, height 0..1, length in steps, velocity 0..1] over `steps` sixteenths, which then repeat from the song's first bar on. */
export interface ClipPreview {
  steps: number;
  drums: boolean;
  notes: [number, number, number, number][];
}

/** Longest stretch shown before it repeats (32 bars); a pattern that needs more to meet its chords again is shown without them. */
const MAX_STEPS = 512;
/** Longer patterns than this do not exist in the app (64 bars): not drawn, or a broken file could stop it. */
const MAX_PATTERN = 1024;
/** Sixteenths per clock tick, for the clock outputs a sequencer can run from. Others (triplets, dividers) are not drawn rather than drawn wrong. */
const TICK: Record<string, number> = { out: 1, s16: 1, s8: 2, s4: 4, bar: 16, bar2: 32, bar4: 64 };

const gcd = (a: number, b: number): number => (b ? gcd(b, a % b) : a);

/** The module as this clip plays it (as engine-client/scenes.ts resolves variants). */
function stateOf(m: ModuleState, variant: string | null): Pick<ModuleState, 'params' | 'pattern'> {
  const v = variant ? m.variants?.find((x) => x.id === variant) : undefined;
  if (!v) return m;
  return v.from ? { params: { ...m.params, ...v.params }, pattern: develop(m.pattern, m.type, v.from) } : v;
}

export function clipPreview(p: Patch, track: string, variant: string | null = null): ClipPreview | null {
  const m = p.modules.find((x) => x.id === track);
  if (!m) return null;
  const { params, pattern } = stateOf(m, variant);
  const num = (k: string, def: number) => {
    const d = SPECS[m.type].params.find((x) => x.id === k);
    const v = typeof params[k] === 'number' ? (params[k] as number) : ((d?.def as number | undefined) ?? def);
    return Math.min(d?.max ?? v, Math.max(d?.min ?? v, v)); // (a file may say anything)
  };
  const clk = p.cables.find((c) => c.to.module === track && c.to.port === 'clk');
  const from = clk && p.modules.find((x) => x.id === clk.from.module);
  const tick = !clk ? 1 : from?.type === 'clock' ? TICK[clk.from.port] : undefined;
  if (!tick) return null;
  if (pattern && 'length' in pattern && !(pattern.length <= MAX_PATTERN)) return null;
  const notes: ClipPreview['notes'] = [];

  if (m.type === 'euclid') {
    if (!clk) return null; // it only moves with a clock
    const n = Math.max(1, Math.round(num('steps', 8)));
    const k = Math.min(n, Math.round(num('pulses', 3)));
    const rot = Math.round(num('rotate', 0));
    for (let i = 0; i < n; i++) if ((((i + rot) % n) * k) % n < k) notes.push([i * tick, 0.5, 1, 0.9]);
    return { steps: n * tick, drums: true, notes };
  }
  if (pattern?.kind === 'drums') {
    const density = num('density', 0.6);
    const rows = DRUM_LANES.filter((lane) => pattern.lanes[lane].w.some((w) => stepFires(w, density, 0, 0.5)));
    rows.forEach((lane, r) => {
      for (let s = 0; s < pattern.length; s++) {
        if (stepFires(pattern.lanes[lane].w[s] ?? 0, density, 0, 0.5)) notes.push([s * tick, rows.length > 1 ? r / (rows.length - 1) : 0.5, 1, pattern.lanes[lane].v[s] ?? 0.8]);
      }
    });
    return pattern.length > 0 && notes.length ? { steps: pattern.length * tick, drums: true, notes } : null;
  }

  // pitches: over the chords, as they are heard
  const cycle = p.harmony.progression.length * Math.max(1, p.harmony.barsPerChord) * 16;
  const at: [number, number, number, number][] = []; // step, midi note, length, velocity
  let steps = 0;
  if (m.type === 'pad') {
    const per = 16 * Math.max(1, p.harmony.barsPerChord);
    steps = cycle;
    for (let g = 0; g < cycle; g += per) for (const d of chordDegrees(chordRootAt(p.harmony, g), 3)) at.push([g, degreeToMidi(p.key, p.scale, d, 3), per, 0.6]);
  } else if (pattern?.kind === 'notes' && pattern.length && m.type !== 'multiseq') {
    const len = pattern.length * tick;
    const both = cycle > 0 ? (len * cycle) / gcd(len, cycle) : len;
    const chords = both <= MAX_STEPS && m.type !== 'chordarp'; // (an arp's degrees count chord notes)
    steps = chords ? both : len;
    const density = num('density', 1);
    for (let g = 0, i = 0; g < steps; g += tick, i++) {
      const st = pattern.steps[i % pattern.length];
      if (!st || !stepFires(st.w, density, 0, 0.5)) continue;
      let root = chords ? chordRootAt(p.harmony, g) : 0;
      if (m.type === 'bass' && root > 3) root -= scaleLength(p.scale);
      at.push([g, degreeToMidi(p.key, p.scale, root + st.deg, 3 + st.oct), Math.max(1, st.len) * tick, st.acc ? 1 : 0.7]);
    }
  }
  if (!steps || !at.length) return null;
  const lo = Math.min(...at.map((n) => n[1]));
  const span = Math.max(...at.map((n) => n[1])) - lo;
  return { steps, drums: false, notes: at.map(([g, n, len, v]) => [g, span ? (n - lo) / span : 0.5, len, v]) };
}
