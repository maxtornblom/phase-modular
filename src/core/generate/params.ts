// Genre-aware randomization of a single module's sound and pattern.
import type { Genre } from '../genres';
import { Rng } from '../rng';
import { DRUM_LANES, type DrumPattern, type ModuleState, type NotePattern, type ParamValue } from '../types';
import { generateDrums } from './drums';
import { generateBass, generateLead, generateSequence } from './melodic';

type P = Record<string, ParamValue>;
const r2 = (n: number) => Math.round(n * 1000) / 1000;

/** Regenerate only the pattern of a module from its current params. */
/** A random acid line: 16 steps over minor-ish semitones, some rests, octave jumps, accents and slides. */
export function generateAcidLine(rng: Rng): NotePattern {
  const notes = [0, 0, 0, 3, 5, 7, 7, 10, 12];
  const steps = Array.from({ length: 16 }, (_, i) => ({
    w: i === 0 || rng.chance(0.75) ? 1 : 0,
    deg: rng.pick(notes),
    oct: rng.chance(0.15) ? 1 : rng.chance(0.1) ? -1 : 0,
    len: 1,
    acc: rng.chance(0.25),
    slide: rng.chance(0.2),
  }));
  return { kind: 'notes', length: 16, steps };
}

/** A random STEPSEQ / SEQ16 line: notes of a minor scale, a few rests; STEPSEQ also accents and ratchets (the slide flag). */
export function generateStepLine(rng: Rng, extras: boolean): NotePattern {
  const notes = [0, 2, 3, 5, 7, 8, 10, 12];
  const steps = Array.from({ length: 16 }, (_, i) => ({
    w: i === 0 || rng.chance(0.7) ? 1 : 0,
    deg: rng.pick(notes),
    oct: rng.chance(0.1) ? 1 : 0,
    len: 1,
    acc: extras && rng.chance(0.2),
    slide: extras && rng.chance(0.1),
  }));
  return { kind: 'notes', length: 16, steps };
}

/** A random arpeggio grid for CHORD ARP (rows R 3 5 ^R ^3 ^5 in the drum lanes): one chord note per step, a few rests. */
export function generateArpGrid(rng: Rng): DrumPattern {
  const lanes = Object.fromEntries(DRUM_LANES.map((l) => [l, { w: Array(16).fill(0), v: Array(16).fill(0.8) }])) as DrumPattern['lanes'];
  const shape = rng.pick(['up', 'updown', 'random'] as const);
  for (let i = 0; i < 16; i++) {
    if (i > 0 && rng.chance(0.15)) continue; // a rest
    const row = shape === 'up' ? i % 6 : shape === 'updown' ? [0, 1, 2, 3, 4, 5, 4, 3, 2, 1][i % 10] : rng.int(0, 5);
    lanes[DRUM_LANES[row]].w[i] = 1;
    lanes[DRUM_LANES[row]].v[i] = i % 4 === 0 ? 1 : 0.75;
  }
  return { kind: 'drums', length: 16, lanes };
}

/** A MULTISEQ pattern: 64 steps, track t at 16t..16t+15. Writes a new line into the edited track; the others stay
 *  (a new module: track A plays, B-D rest). */
export function generateMultiSeq(rng: Rng, edit: number, old?: NotePattern): NotePattern {
  const rest = () => ({ w: 0, deg: 0, oct: 0, len: 1, acc: false, slide: false, tie: false, rat: 1 });
  const steps = Array.from({ length: 64 }, (_, i) => ({ ...(old?.steps[i] ?? rest()) }));
  const notes = [0, 3, 5, 7, 10, 12];
  for (let i = 0; i < 16; i++) {
    const hit = i === 0 || rng.chance(i % 2 === 0 ? 0.75 : 0.35);
    steps[edit * 16 + i] = { ...rest(), w: hit ? (i % 4 === 0 && rng.chance(0.6) ? 1 : 0.7) : 0, deg: i === 0 ? 0 : rng.pick(notes), slide: hit && i > 0 && rng.chance(0.1) };
  }
  return { kind: 'notes', length: 64, steps };
}

export function regeneratePattern(m: ModuleState, rng: Rng): ModuleState['pattern'] {
  const p = m.params;
  switch (m.type) {
    case 'drums':
      return generateDrums(rng, String(p.style));
    case 'bass':
      return generateBass(rng, String(p.style));
    case 'lead':
      return generateLead(rng, String(p.mode));
    case 'drumseq':
      return generateDrums(rng, String(p.style));
    case 'acidseq':
      return generateAcidLine(rng);
    case 'stepseq':
    case 'seq16':
      return generateStepLine(rng, m.type === 'stepseq');
    case 'chordarp':
      return generateArpGrid(rng);
    case 'multiseq':
      return generateMultiSeq(rng, Math.max(0, 'abcd'.indexOf(String(p.edit ?? 'a'))), m.pattern?.kind === 'notes' ? m.pattern : undefined);
    case 'sequencer':
      return generateSequence(rng, Number(p.length), Number(p.range), String(p.mode), p.rhythm === 'euclid' ? Number(p.pulses ?? 5) : 0);
    default:
      return undefined;
  }
}

export function randomParams(m: ModuleState, g: Genre, rng: Rng): P {
  const R = (a: number, b: number) => r2(rng.range(a, b));
  const dens = () => R(g.density[0], g.density[1]);
  const p: P = { ...m.params };
  switch (m.type) {
    case 'clock':
      rng.weighted([['1', 8], ['2', 1], ['0.5', 1]]); // keeps the random sequence the same; the clock always starts at normal speed
      p.rate = '1';
      break;
    case 'drumseq':
      Object.assign(p, { style: rng.pick(g.drumStyles), density: Math.min(1, dens() + 0.1), prob: R(0.05, 0.35), variation: R(0.4, 0.8) });
      break;
    case 'kick':
      // a lower, longer kick and more bass sub: generated mixes sat about 4 dB light below 60 Hz and heavy at
      // 60-250 Hz next to reference techno demos (same draws as before, only the ranges moved)
      Object.assign(p, { tune: R(36, 51), decay: Math.min(1.2, R(g.kickDecay[0], g.kickDecay[1]) * 1.35), drive: (g.family ?? g.id) === 'industrial' ? R(0.4, 0.9) : R(0, 0.35), level: R(0.85, 0.95) });
      break;
    case 'snare':
      Object.assign(p, { tone: R(0.2, 0.8), level: R(0.45, 0.65) });
      break;
    case 'clap':
      Object.assign(p, { level: R(0.45, 0.65) });
      break;
    case 'hat':
      Object.assign(p, { decay: R(0.1, 0.5), tone: R(0.3, 0.8), level: R(0.35, 0.55) });
      break;
    case 'perc':
      Object.assign(p, { tune: R(0.1, 0.9), level: R(0.3, 0.5) });
      break;
    case 'acid':
      Object.assign(p, { wave: rng.pick(['saw', 'square']), cutoff: R(g.bassCutoff[0], g.bassCutoff[1]), res: R(6, 14), envAmt: R(0.5, 0.9), decay: R(0.08, 0.35), drive: R(g.bassDrive[0], g.bassDrive[1]), glide: R(0.04, 0.09), level: R(0.7, 0.82) });
      break;
    case 'drums':
      Object.assign(p, {
        style: rng.pick(g.drumStyles), density: Math.min(1, dens() + 0.1), prob: R(0.05, 0.35), variation: R(0.4, 0.8),
        kickTune: R(36, 51), kickDecay: Math.min(1.2, R(g.kickDecay[0], g.kickDecay[1]) * 1.35), kickDrive: (g.family ?? g.id) === 'industrial' ? R(0.4, 0.9) : R(0, 0.35),
        snareTone: R(0.2, 0.8), hatDecay: R(0.1, 0.5), hatTone: R(0.3, 0.8), percTune: R(0.1, 0.9),
        kickLevel: R(0.85, 0.95), snareLevel: R(0.45, 0.65), clapLevel: R(0.45, 0.65), hatLevel: R(0.35, 0.55), ohhLevel: R(0.3, 0.45), percLevel: R(0.3, 0.5),
      });
      break;
    case 'bass': {
      const style = rng.pick(g.bassStyles);
      Object.assign(p, {
        style, wave: rng.pick(g.bassWaves), density: Math.min(1, dens() + 0.15), prob: R(0.05, 0.25), variation: R(0.3, 0.6),
        octave: style === 'acid' ? 2 : 1, sub: style === 'acid' ? 0 : R(0.45, 0.85), cutoff: R(g.bassCutoff[0], g.bassCutoff[1]),
        res: R(g.bassRes[0], g.bassRes[1]), envAmt: style === 'acid' ? R(0.5, 0.9) : R(0.2, 0.6), decay: style === 'sub' ? R(0.3, 0.8) : R(0.08, 0.35),
        drive: R(g.bassDrive[0], g.bassDrive[1]), glide: style === 'acid' ? R(0.04, 0.09) : R(0.01, 0.05), level: R(0.7, 0.82),
      });
      break;
    }
    case 'lead': {
      const mode = rng.pick(g.leadModes);
      const env: Record<string, [number, number, number, number]> = {
        stab: [0.002, R(0.12, 0.3), R(0, 0.2), R(0.1, 0.3)],
        melody: [R(0.005, 0.05), R(0.2, 0.6), R(0.3, 0.6), R(0.2, 0.8)],
        arp: [0.002, R(0.08, 0.25), R(0.1, 0.3), R(0.08, 0.3)],
        riff: [0.003, R(0.1, 0.3), R(0.1, 0.4), R(0.1, 0.3)],
        cell: [0.003, R(0.1, 0.25), R(0.2, 0.4), R(0.1, 0.25)],
      };
      const [a, d, s, rl] = env[mode];
      Object.assign(p, {
        mode, arpDir: rng.pick(['up', 'down', 'updown', 'random']), wave: rng.pick(g.leadWaves), wave2: rng.pick(['none', 'saw', 'square', 'triangle', 'sine']),
        density: Math.min(1, dens() + (mode === 'arp' ? 0.25 : 0)), prob: R(0.1, 0.35), variation: R(0.35, 0.7), octave: mode === 'stab' ? 4 : rng.pick([4, 5]),
        detune: R(3, 20), attack: a, decay: d, sustain: s, release: rl, cutoff: R(900, 5000), res: R(0, 9), envAmt: R(0.2, 0.7),
        modRate: R(0.2, 6), modDepth: R(0, 0.3), modDest: rng.pick(['cutoff', 'cutoff', 'pitch']), level: R(0.38, 0.52),
        fmAmt: rng.chance(0.25) ? R(0.1, 0.5) : 0, fmRatio: rng.pick([0.5, 1, 2, 3, 3.5, 4]),
      });
      break;
    }
    case 'pad': {
      const movement = rng.pick(g.padMoves);
      Object.assign(p, {
        movement, voicing: rng.pick(['triad', 'seventh', 'seventh', 'ninth']), wave: rng.pick(['saw', 'saw', 'triangle', 'square']), octave: rng.pick([3, 4]),
        detune: R(6, 25), attack: movement === 'swell' ? R(1.5, 3.5) : movement === 'stab' ? 0.01 : R(0.3, 1.2), release: movement === 'stab' ? R(0.2, 0.5) : R(1, 4),
        cutoff: R(600, 3000), res: R(0, 4), chorus: R(0.3, 0.8), space: R(0.3, 0.8), level: R(0.28, 0.42),
      });
      break;
    }
    case 'sequencer':
      Object.assign(p, {
        length: rng.pick(['8', '12', '16', '16', '32']), density: dens(), prob: R(0.1, 0.4), evolve: R(0.1, 0.6), range: rng.int(4, 9), octave: rng.pick([3, 4]), gate: R(0.3, 1),
      });
      break;
    case 'lfo':
      Object.assign(p, { shape: rng.pick(['sine', 'triangle', 'sine', 'sawtooth', 'random']), rate: rng.pick(['4', '8', '16', '32', '2']), depth: R(0.2, 0.7) });
      break;
    case 'reverb':
      Object.assign(p, { size: R(1.5, 6), damp: R(0.2, 0.6), predelay: R(0, 0.05), mix: R(0.2, 0.45) });
      break;
    case 'delay':
      Object.assign(p, { time: rng.pick(['0.75', '0.5', '1', '1.5']), feedback: R(0.3, 0.6), tone: R(2000, 6000), pingpong: rng.chance(0.7), mix: R(0.15, 0.35) });
      break;
    case 'chorus':
      Object.assign(p, { rate: R(0.3, 1.5), depth: R(0.3, 0.7), mix: R(0.3, 0.6) });
      break;
    case 'flanger':
      Object.assign(p, { rate: R(0.08, 0.6), depth: R(0.4, 0.9), feedback: R(0.2, 0.7), mix: R(0.3, 0.6) });
      break;
    case 'distortion':
      Object.assign(p, { mode: rng.pick(['soft', 'hard', 'fold']), drive: R(0.2, 0.7), tone: R(2000, 8000), mix: R(0.3, 0.8), level: R(0.6, 0.75) });
      break;
    case 'lowpass':
      Object.assign(p, { cutoff: R(1500, 6000), res: R(0, 6) });
      break;
    case 'highpass':
      Object.assign(p, { cutoff: R(80, 300), res: R(0, 3) });
      break;
    case 'compressor':
      Object.assign(p, { threshold: R(-24, -12), ratio: R(2, 6), attack: R(0.003, 0.03), release: R(0.1, 0.3), makeup: R(2, 6) });
      break;
    case 'bitcrusher':
      Object.assign(p, { bits: rng.int(4, 10), rate: rng.int(1, 8), mix: R(0.2, 0.5) });
      break;
    case 'duck':
      Object.assign(p, { depth: R(0.5, 0.9), release: R(0.12, 0.35), every: '1', shape: R(0.3, 0.8) });
      break;
    case 'eq':
      Object.assign(p, { low: R(-3, 4), mid: R(-4, 4), freq: R(500, 3000), high: R(-4, 3) });
      break;
    case 'fold':
      Object.assign(p, { drive: R(1.5, 5), mix: R(0.3, 0.7) });
      break;
    case 'tremolo':
      Object.assign(p, { rate: R(2, 8), depth: R(0.2, 0.6) });
      break;
    case 'ringmod':
      Object.assign(p, { freq: R(80, 600), mix: R(0.2, 0.6) });
      break;
    case 'noise':
      Object.assign(p, { colour: rng.pick(['white', 'pink', 'brown']), tone: R(1500, 9000), level: R(0.2, 0.45) });
      break;
    case 'osc':
      Object.assign(p, { wave: rng.pick(['sine', 'triangle', 'saw']), freq: R(55, 440), fine: R(-15, 15), level: R(0.25, 0.5) });
      break;
    case 'drone':
      Object.assign(p, { wave: rng.pick(['saw', 'square', 'triangle']), interval: rng.pick(['root', 'root', 'fifth', 'third']), octave: rng.int(-1, 1), detune: R(4, 16), cutoff: R(300, 1600), level: R(0.3, 0.5) });
      break;
    case 'transient':
      Object.assign(p, { attack: R(0.2, 0.8), sustain: R(-0.3, 0.3) });
      break;
    default:
      break;
  }
  if ((g.family ?? g.id) === 'krautrock') {
    // tight steps (no random note dropping), with slow structured change over several bars
    if (m.type === 'drums') Object.assign(p, { prob: 0, variation: R(0.2, 0.35), hatDecay: R(0.05, 0.2), percTune: R(0.3, 0.8) });
    if (m.type === 'bass') Object.assign(p, { prob: 0, variation: R(0.1, 0.2) });
    if (m.type === 'lead') Object.assign(p, { prob: 0, variation: R(0.25, 0.4), modDepth: R(0, 0.06) });
    if (m.type === 'lfo') Object.assign(p, { shape: rng.pick(['sine', 'triangle']), rate: rng.pick(['16', '32']), depth: R(0.2, 0.5) });
  }
  if ((g.family ?? g.id) === 'dub') {
    // long, regenerating echoes and a wet space; the bass stays tight under them
    if (m.type === 'delay') Object.assign(p, { time: rng.pick(['0.75', '1', '1.5', '2']), feedback: R(0.5, 0.76), mix: R(0.4, 0.7), pingpong: rng.chance(0.4) });
    if (m.type === 'reverb') Object.assign(p, { size: R(3, 7), mix: R(0.3, 0.55) });
  }
  if ((g.family ?? g.id) === 'chaos') {
    // random note dropping everywhere, wild fast modulation
    if (m.type === 'drums' || m.type === 'bass' || m.type === 'lead') Object.assign(p, { prob: R(0.2, 0.5), variation: R(0.3, 0.7) });
    if (m.type === 'lfo') Object.assign(p, { shape: rng.pick(['random', 'sawtooth', 'square', 'triangle']), rate: rng.pick(['0.25', '0.5', '1', '2']), depth: R(0.6, 1) });
  }
  return p;
}

/** Randomize a module's params and pattern. Locked modules are returned unchanged. */
export function randomizeModule(m: ModuleState, g: Genre, rng: Rng): ModuleState {
  if (m.locked) return m;
  const params = randomParams(m, g, rng);
  const next: ModuleState = { ...m, params };
  const pattern = regeneratePattern(next, rng);
  return pattern ? { ...next, pattern } : next;
}
