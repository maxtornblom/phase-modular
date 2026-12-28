// Genre-aware randomization of a single module's sound and pattern.
import { isEasyDnb } from './characters';
import type { Genre } from '../genres';
import { Rng } from '../rng';
import { DRUM_LANES, type DrumPattern, type ModuleState, type NotePattern, type ParamValue } from '../types';
import { generateDrums } from './drums';
import { hardKick, hardTechnoKick, isHardstyle, isHardTechno } from './hardstyle';
import type { Tonal } from './lines';
import { bestOf, musicality, writeAcid, writeAcidPhrase } from './phrases';
import { bassTone } from './sounds';
import { generateBass, generateLead, generateSequence } from './melodic';

type P = Record<string, ParamValue>;
const r2 = (n: number) => Math.round(n * 1000) / 1000;

/** Note pools of acid lines, in semitones, root first: minor, phrygian, blues, bare fifths and octaves. */
const ACID_POOLS = [[0, 12, 3, 7, 10], [0, 1, 12, 7], [0, 3, 5, 6, 10], [0, 12, 7], [0, 10, 12, 3], [0, 3, 7, 12, 5]];
/** A random acid line: a short cell that repeats and turns, octave jumps, accents and slides. Over several bars: a phrase that develops it. */
export function generateAcidLine(rng: Rng, bars = 1): NotePattern {
  const pool = rng.pick(ACID_POOLS);
  return bars > 1 ? writeAcidPhrase(rng, pool, bars) : writeAcid(rng, pool);
}

/** A random STEPSEQ / SEQ16 line: notes of a minor scale, a few rests; STEPSEQ also accents and ratchets (the slide flag). */
export function generateStepLine(rng: Rng, extras: boolean): NotePattern {
  const minor = [0, 2, 3, 5, 7, 8, 10];
  return bestOf(6, () => {
    const cell = rng.pick([4, 6, 8, 8]);
    const figure = Array.from({ length: cell }, (_, i) => ({ on: i === 0 || rng.chance(0.65), n: 0 }));
    let n = rng.pick([0, 0, 2, 4]);
    for (const f of figure) {
      f.n = n;
      n = Math.max(0, Math.min(7, n + rng.pick([-2, -1, -1, 0, 1, 1, 2, 4])));
    }
    const steps = Array.from({ length: 16 }, (_, i) => {
      const f = figure[i % cell];
      const at = i >= 12 && rng.chance(0.4) ? rng.int(0, 5) : f.n;
      return { w: f.on ? 1 : 0, deg: at === 7 ? 12 : minor[at], oct: 0, len: 1, acc: extras && (i % 4 === 0 ? rng.chance(0.4) : rng.chance(0.1)), slide: extras && rng.chance(0.08) };
    });
    return { kind: 'notes', length: 16, steps } as NotePattern;
  }, (p) => musicality({ ...p, steps: p.steps.map((x) => ({ ...x, deg: x.deg === 12 ? 7 : minor.indexOf(x.deg) })) }));
}

/** A random arpeggio grid for CHORD ARP (rows R 3 5 ^R ^3 ^5 in the drum lanes): one chord note per step, a few rests. */
export function generateArpGrid(rng: Rng): DrumPattern {
  const lanes = Object.fromEntries(DRUM_LANES.map((l) => [l, { w: Array(16).fill(0), v: Array(16).fill(0.8) }])) as DrumPattern['lanes'];
  const shape = rng.pick(['up', 'down', 'updown', 'random', 'cell', 'cell'] as const);
  const cell = Array.from({ length: rng.pick([3, 4, 5, 6, 8]) }, () => rng.int(0, 5));
  const rests = rng.pick([[], [3, 11], [2, 5, 10, 13], [6, 7, 14, 15], [1, 4, 7, 9, 12, 15], [5, 13], [3, 7, 11, 15]]);
  for (let i = 0; i < 16; i++) {
    if (rests.includes(i)) continue;
    const row = shape === 'up' ? i % 6 : shape === 'down' ? 5 - (i % 6) : shape === 'cell' ? cell[i % cell.length] : shape === 'updown' ? [0, 1, 2, 3, 4, 5, 4, 3, 2, 1][i % 10] : rng.int(0, 5);
    lanes[DRUM_LANES[row]].w[i] = 1;
    lanes[DRUM_LANES[row]].v[i] = i % 4 === 0 ? 1 : 0.75;
  }
  return { kind: 'drums', length: 16, lanes };
}

/** A MULTISEQ pattern: 64 steps, track t at 16t..16t+15, and 64 more for the second bars once there are any (till then a second bar is the
 *  first one again). `two`: the edited track is longer than a bar. Writes a new line into the edited track; the others stay
 *  (a new module: track A plays, B-D rest). */
export function generateMultiSeq(rng: Rng, edit: number, old?: NotePattern, two = false): NotePattern {
  const rest = () => ({ w: 0, deg: 0, oct: 0, len: 1, acc: false, slide: false, tie: false, rat: 1 });
  const steps = Array.from({ length: 64 }, (_, i) => ({ ...(old?.steps[i] ?? rest()) }));
  if (two || (old?.steps.length ?? 0) > 64) steps.push(...Array.from({ length: 64 }, (_, i) => ({ ...(old?.steps[64 + i] ?? steps[i]) })));
  const notes = [0, 3, 5, 7, 10, 12];
  for (let i = 0; i < 16; i++) {
    const hit = i === 0 || rng.chance(i % 2 === 0 ? 0.75 : 0.35);
    steps[edit * 16 + i] = { ...rest(), w: hit ? (i % 4 === 0 && rng.chance(0.6) ? 1 : 0.7) : 0, deg: i === 0 ? 0 : rng.pick(notes), slide: hit && i > 0 && rng.chance(0.1) };
  }
  if (steps.length > 64) {
    // the second bar says the same and ends another way
    const turn = rng.pick([8, 8, 10, 12]);
    for (let i = 0; i < 16; i++) steps[64 + edit * 16 + i] = { ...steps[edit * 16 + i], ...(i >= turn && steps[edit * 16 + i].w > 0 ? { deg: rng.pick(notes) } : {}) };
  }
  return { kind: 'notes', length: steps.length, steps };
}

/** Regenerate only the pattern of a module from its current params. */
export function regeneratePattern(m: ModuleState, rng: Rng, tonal?: Tonal): ModuleState['pattern'] {
  const p = m.params;
  switch (m.type) {
    case 'drums':
      return generateDrums(rng, String(p.style));
    case 'bass':
      return generateBass(rng, String(p.style), tonal);
    case 'lead':
      return generateLead(rng, String(p.mode), tonal);
    case 'drumseq':
      return generateDrums(rng, String(p.style));
    case 'acidseq':
      return generateAcidLine(rng, Math.ceil(Number(p.length ?? 16) / 16));
    case 'stepseq':
    case 'seq16':
      return generateStepLine(rng, m.type === 'stepseq');
    case 'chordarp':
      return generateArpGrid(rng);
    case 'multiseq':
      return generateMultiSeq(rng, Math.max(0, 'abcd'.indexOf(String(p.edit ?? 'a'))), m.pattern?.kind === 'notes' ? m.pattern : undefined, Number(p[`${p.edit ?? 'a'}_len`] ?? 16) > 16);
    case 'sequencer':
      return generateSequence(rng, Number(p.length), Number(p.range), String(p.mode), p.rhythm === 'euclid' ? Number(p.pulses ?? 5) : 0);
    default:
      return undefined;
  }
}

const LOW_KICK = ['detroit', 'berlin', 'industrial', 'acid', 'trance', 'electro', 'hardtechno'];

/** How much longer a generated kick rings than the style's range says; some styles (tech house, house, psytrance...) take theirs as written. */
const ring = (g: Genre): number => (['techhouse', 'hardgroove', 'house', 'psytrance', 'dubtechno', 'dubstep', 'nudisco', 'triphop', 'krautrock'].includes(g.family ?? g.id) ? 1 : 1.35);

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
      Object.assign(p, { tune: R(36, 51), decay: Math.min(1.2, R(g.kickDecay[0], g.kickDecay[1]) * ring(g)), drive: (g.family ?? g.id) === 'industrial' ? R(0.4, 0.9) : R(0, 0.35), level: R(0.85, 0.95) });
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
        kickTune: R(36, 51), kickDecay: Math.min(1.2, R(g.kickDecay[0], g.kickDecay[1]) * ring(g)), kickDrive: (g.family ?? g.id) === 'industrial' ? R(0.4, 0.9) : R(0, 0.35),
        snareTone: R(0.2, 0.8), hatDecay: R(0.1, 0.5), hatTone: R(0.3, 0.8), percTune: R(0.1, 0.9),
        kickLevel: R(0.85, 0.95), snareLevel: R(0.45, 0.65), clapLevel: R(0.45, 0.65), hatLevel: R(0.35, 0.55), ohhLevel: R(0.3, 0.45), percLevel: R(0.3, 0.5),
      });
      break;
    case 'bass': {
      const style = rng.pick(g.bassStyles);
      Object.assign(p, {
        style, wave: rng.pick(g.bassWaves), density: Math.min(1, dens() + 0.15), prob: R(0.05, 0.2), variation: R(0.04, 0.12), // the phrase is written: the engine may only touch it up
        octave: style === 'acid' ? 2 : 1, sub: style === 'acid' ? R(0.1, 0.25) : R(0.45, 0.85), cutoff: R(g.bassCutoff[0], g.bassCutoff[1]),
        res: R(g.bassRes[0], g.bassRes[1]), envAmt: style === 'acid' ? R(0.5, 0.9) : R(0.2, 0.6), decay: style === 'sub' ? R(0.3, 0.8) : R(0.08, 0.35),
        drive: R(g.bassDrive[0], g.bassDrive[1]), glide: style === 'acid' ? R(0.04, 0.09) : R(0.01, 0.05), level: R(0.7, 0.82),
      }, style === 'acid' ? {} : bassTone(g.family ?? g.id, rng));
      break;
    }
    case 'lead': {
      // an arpeggio is mostly written out (CELL), which gives it holes and moving voices; ARP itself runs up and down the chord
      const drawn = rng.pick(g.leadModes);
      const mode = drawn === 'arp' && rng.chance(0.65) ? 'cell' : drawn;
      const env: Record<string, [number, number, number, number]> = {
        stab: [0.002, R(0.12, 0.3), R(0, 0.2), R(0.1, 0.3)],
        melody: [R(0.005, 0.05), R(0.2, 0.6), R(0.3, 0.6), R(0.2, 0.8)],
        arp: [0.002, R(0.08, 0.25), R(0.1, 0.3), R(0.08, 0.3)],
        riff: [0.003, R(0.1, 0.3), R(0.1, 0.4), R(0.1, 0.3)],
        cell: [0.003, R(0.1, 0.25), R(0.2, 0.4), R(0.1, 0.25)],
        anthem: [0.003, 0.25, 0.7, 0.14],
      };
      const [a, d, s, rl] = env[mode];
      Object.assign(p, {
        mode, arpDir: rng.pick(['up', 'down', 'updown', 'random']), wave: rng.pick(g.leadWaves), wave2: rng.pick(['none', 'saw', 'square', 'triangle', 'sine']),
        density: Math.min(1, dens() + (mode === 'arp' ? 0.25 : 0)), prob: R(0.05, 0.2), variation: R(0.05, 0.15), octave: mode === 'stab' ? 4 : rng.pick([4, 5]),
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
        length: rng.pick(['8', '12', '16', '16', '32']), density: dens(), prob: R(0.05, 0.25), evolve: R(0, 0.2), range: rng.int(4, 9), octave: rng.pick([3, 4]), gate: R(0.3, 1),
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
    // machines play this: every hit and every note as written, short and dry, bar after bar. The tune is in the middle, the hiss stays away
    const stiff = g.character === 'robot' || g.character === 'wood';
    if (m.type === 'drums' || m.type === 'drumseq') Object.assign(p, { prob: 0, variation: 0, density: 0.95 });
    if (m.type === 'drums') Object.assign(p, {
      kickTune: R(47, 57), kickDrive: R(0, 0.1), snareTone: R(0.05, 0.25), hatDecay: R(0.05, 0.16), hatTone: R(0.05, 0.3), percTune: R(0.55, 0.85),
      snareLevel: R(0.6, 0.72), hatLevel: R(0.6, 0.75), ohhLevel: R(0.4, 0.5), percLevel: g.character === 'wood' ? R(0.6, 0.75) : R(0.38, 0.5),
    });
    if (m.type === 'bass') Object.assign(p, { prob: 0, variation: 0, sub: R(0.2, 0.45), level: ['running', 'arpbass'].includes(String(p.style)) ? R(0.48, 0.58) : R(0.6, 0.72), cutoff: Math.round(Math.min(2400, Number(p.cutoff) * 1.3)) });
    if (m.type === 'lead') {
      // a long note sings: a light, steady vibrato
      const sings = p.mode === 'melody';
      Object.assign(p, {
        prob: 0, variation: 0, octave: p.mode === 'riff' ? 4 : rng.pick([4, 5]), wave2: rng.pick(['none', 'none', 'square', 'saw']), detune: R(3, 9), cutoff: Math.round(rng.range(4000, 7500)), res: R(0, 4), envAmt: R(0.2, 0.45), fmAmt: 0,
        level: sings ? R(0.4, 0.5) : R(0.45, 0.58), modDest: 'pitch', modRate: R(5, 6), modDepth: sings ? R(0.2, 0.4) : 0, ...(sings ? { attack: R(0.008, 0.03), sustain: R(0.55, 0.8), release: R(0.15, 0.4) } : {}),
      });
    }
    // the strings of the time: one chord, wide open, without a hall behind it
    if (m.type === 'pad') Object.assign(p, { voicing: rng.pick(['triad', 'triad', 'triad', 'seventh']), wave: rng.pick(['saw', 'saw', 'square']), detune: R(5, 12), attack: p.movement === 'stab' ? 0.01 : R(0.15, 0.6), release: p.movement === 'stab' ? R(0.12, 0.3) : R(0.4, 1.2), cutoff: Math.round(rng.range(3000, 6000)), octave: rng.pick([3, 4, 4]), res: R(0, 2), chorus: R(0.1, 0.25), space: R(0.08, 0.25), level: R(0.32, 0.46) });
    if (m.type === 'warmwash') Object.assign(p, { mode: 'ensemble', rate: R(0.3, 0.5), depth: R(0.4, 0.7), fbk: 0, tube: R(0.05, 0.2), mix: R(0.5, 0.7) });
    // a filter that jumps to another place on every eighth, or one that opens and closes over two bars
    if (m.type === 'lfo') Object.assign(p, stiff ? { shape: 'random', rate: rng.pick(['0.5', '1']), depth: R(0.2, 0.35) } : { shape: rng.pick(['sine', 'triangle']), rate: '8', depth: R(0.25, 0.45) });
    if (m.type === 'delay') Object.assign(p, { time: rng.pick(['0.5', '0.75', '1']), feedback: R(0.25, 0.42), tone: Math.round(rng.range(1800, 3200)), wow: R(0.15, 0.35), tapedrive: R(0.1, 0.25), mix: R(0.18, 0.3), pingpong: rng.chance(0.5) });
    if (m.type === 'reverb') Object.assign(p, { size: R(0.8, 1.6), damp: R(0.4, 0.7), mix: R(0.12, 0.22) });
  }
  if ((g.family ?? g.id) === 'dub') {
    // long, regenerating echoes and a wet space; the bass stays tight under them
    if (m.type === 'delay') Object.assign(p, { time: rng.pick(['0.75', '1', '1.5', '2']), feedback: R(0.5, 0.76), mix: R(0.4, 0.7), pingpong: rng.chance(0.4) });
    if (m.type === 'reverb') Object.assign(p, { size: R(3, 7), mix: R(0.3, 0.55) });
    // the chords are the light in a dub mix: bright, up front; the bass is round but has a body above the sub
    if (m.type === 'bass') Object.assign(p, { level: R(0.56, 0.66), sub: R(0.3, 0.5), cutoff: R(320, 800), drive: R(0.12, 0.3), wave: rng.pick(['triangle', 'triangle', 'saw']) });
    if (m.type === 'lead') Object.assign(p, { level: R(0.5, 0.62), cutoff: R(2200, 5500), attack: 0.002, wave: rng.pick(['saw', 'square']) });
    if (m.type === 'pad') Object.assign(p, { level: R(0.36, 0.48), cutoff: R(1600, 3800) });
    if (m.type === 'drums') Object.assign(p, { hatLevel: R(0.5, 0.65), ohhLevel: R(0.42, 0.55), percLevel: R(0.42, 0.55), hatTone: R(0.55, 0.85), density: R(0.6, 0.8) });
    if (m.type === 'bass' || m.type === 'lead') p.density = R(0.65, 0.85);
  }
  if (LOW_KICK.includes(g.family ?? g.id)) {
    // the weight of these styles is under 60 Hz: a kick that settles there and has the time to
    if (m.type === 'drums') Object.assign(p, { kickTune: R(36, 45), kickDecay: Math.max(Number(p.kickDecay), R(0.55, 0.8)) });
    if (m.type === 'kick') Object.assign(p, { tune: R(36, 45), decay: Math.max(Number(p.decay), R(0.55, 0.8)) });
  }
  if (isEasyDnb(g) && (m.type === 'drums' || m.type === 'drumseq')) Object.assign(p, { prob: R(0, 0.06), variation: R(0.05, 0.2), density: R(0.75, 0.85) }); // (the beat is the point: it stays)
  if (['dnb', 'ukg'].includes(g.family ?? g.id)) {
    // broken beats live in the middle: a cracking snare, open chords and leads
    if (m.type === 'drums') Object.assign(p, { snareTone: R(0.1, 0.45), hatTone: R(0.2, 0.45), kickDecay: R(0.25, 0.42) }); // (the hats lower, between the snare and the air)
    if (m.type === 'lead') p.cutoff = R(3500, 9000);
    // the chords stay out of the way of the bass: an octave up, and open
    if (m.type === 'pad') {
      Object.assign(p, { cutoff: R(3500, 8000), octave: 4, wave: rng.pick(['saw', 'square']) });
      // (one that is held would lie over everything as a buzz: 3000 to 4800)
      if (p.movement === 'sustain' || p.movement === 'swell') p.cutoff = Math.round(3000 + (Number(p.cutoff) - 3500) * 0.4);
    }
  }
  if (isHardTechno(g)) {
    // the kick stops short of the next one and everything above it is brief; little bass
    if (m.type === 'hardkick') Object.assign(p, hardTechnoKick(rng, Number(p.pitch)));
    if (m.type === 'drums') Object.assign(p, { prob: 0, variation: R(0.05, 0.2), kickDecay: R(0.25, 0.4), kickDrive: R(0.85, 1) });
    if (m.type === 'drumseq') Object.assign(p, { prob: 0, variation: R(0.05, 0.2) });
    if (m.type === 'bass') Object.assign(p, { density: R(0.3, 0.5), decay: R(0.08, 0.18) });
    if (m.type === 'lead') Object.assign(p, { octave: 4, cutoff: R(2500, 6000), res: R(8, 14), decay: R(0.06, 0.18) });
  }
  if ((g.family ?? g.id) === 'techhouse') {
    // a busy, short bass in front; nothing rings on
    if (m.type === 'bass') Object.assign(p, { density: R(0.62, 0.78), decay: R(0.08, 0.2) });
    if (m.type === 'lead') p.decay = R(0.06, 0.2);
  }
  if ((g.family ?? g.id) === 'hardgroove') {
    // the figures repeat as written
    if (m.type === 'drums' || m.type === 'drumseq') Object.assign(p, { prob: 0, variation: R(0.05, 0.15) });
  }
  if ((g.family ?? g.id) === 'house') {
    // a round bass under bright chords
    if (m.type === 'bass') Object.assign(p, { density: R(0.62, 0.78), decay: R(0.14, 0.3) });
    if (m.type === 'pad') Object.assign(p, { voicing: rng.pick(['triad', 'seventh', 'seventh']), wave: rng.pick(['square', 'triangle', 'saw']), octave: 3, detune: R(4, 9), attack: 0.01, release: R(0.15, 0.3), cutoff: Math.round(rng.range(2200, 4800)), res: R(0, 2), space: R(0.2, 0.4), level: R(0.36, 0.46) });
    if (m.type === 'reverb') Object.assign(p, { size: R(1.6, 2.8), mix: R(0.22, 0.34) });
  }
  if ((g.family ?? g.id) === 'psytrance') {
    // every bass note is played, short and dry; the leads twist
    if (m.type === 'drums' || m.type === 'drumseq') Object.assign(p, { prob: 0, variation: R(0.03, 0.12) });
    if (m.type === 'drums') Object.assign(p, { kickDrive: R(0.15, 0.4), clapLevel: R(0.3, 0.45) });
    if (m.type === 'bass') Object.assign(p, { density: 1, prob: 0, variation: 0, decay: R(0.07, 0.13), envAmt: R(0.5, 0.8), glide: 0 });
    if (m.type === 'lead') Object.assign(p, { prob: 0, variation: R(0.04, 0.12), octave: 4, decay: R(0.06, 0.18), cutoff: Math.round(rng.range(1500, 4500)), res: R(7, 13), envAmt: R(0.5, 0.9), modDest: 'cutoff', modDepth: R(0.25, 0.55), fmAmt: R(0.2, 0.55) });
    if (m.type === 'delay') Object.assign(p, { time: rng.pick(['0.75', '0.5']), feedback: R(0.3, 0.5), mix: R(0.18, 0.3) });
  }
  if ((g.family ?? g.id) === 'dubtechno') {
    // quiet top, deep sub, and the echo and the room do the playing
    if (m.type === 'drums') Object.assign(p, { prob: 0, kickDrive: R(0, 0.15), hatDecay: R(0.05, 0.2), hatTone: R(0.2, 0.45), hatLevel: R(0.22, 0.34), percLevel: R(0.25, 0.38), clapLevel: R(0.3, 0.45) });
    if (m.type === 'bass') Object.assign(p, { sub: R(0.55, 0.75), decay: R(0.35, 0.7) });
    if (m.type === 'pad') Object.assign(p, { voicing: rng.pick(['triad', 'seventh', 'seventh']), wave: rng.pick(['saw', 'saw', 'square']), octave: 4, detune: R(5, 12), attack: 0.01, release: R(0.4, 0.65), cutoff: Math.round(rng.range(1100, 2100)), res: R(0.5, 3), chorus: R(0.2, 0.45), space: R(0.75, 0.9), level: R(0.45, 0.55) });
    if (m.type === 'lowpass') Object.assign(p, { cutoff: Math.round(rng.range(800, 1500)), res: R(1, 4) });
    if (m.type === 'eq') Object.assign(p, { low: R(-3, -1), mid: R(0.5, 2.5), freq: Math.round(rng.range(380, 480)), high: R(-3, -1) });
    if (m.type === 'delay') Object.assign(p, { time: '0.75', feedback: R(0.58, 0.74), tone: R(1800, 3200), mix: R(0.5, 0.62), pingpong: true });
    if (m.type === 'reverb') Object.assign(p, { size: R(5, 7.5), damp: R(0.45, 0.7), mix: R(0.45, 0.58) });
  }
  if ((g.family ?? g.id) === 'dubstep') {
    // few hits, each with weight, and a dark room behind them; the bass holds its notes for the wobble
    if (m.type === 'drums') Object.assign(p, { prob: R(0, 0.1), variation: R(0.1, 0.25), kickTune: R(44, 54), kickDrive: R(0.1, 0.35), snareTone: R(0.25, 0.5), hatTone: R(0.3, 0.55), hatLevel: R(0.5, 0.65), ohhLevel: R(0.4, 0.55), snareLevel: R(0.7, 0.85), clapLevel: R(0.5, 0.65) });
    if (m.type === 'bass') Object.assign(p, { density: R(0.75, 0.9), prob: 0, variation: R(0, 0.05), glide: R(0.02, 0.06) });
    if (m.type === 'pad') Object.assign(p, { voicing: 'seventh', wave: rng.pick(['saw', 'square']), octave: 3, attack: 0.01, release: R(0.5, 1), cutoff: Math.round(rng.range(600, 1300)), space: R(0.6, 0.85), level: R(0.34, 0.44) });
    if (m.type === 'delay') Object.assign(p, { time: rng.pick(['0.75', '1.5']), feedback: R(0.5, 0.68), tone: R(1500, 3000), mix: R(0.3, 0.45), pingpong: true });
    if (m.type === 'reverb') Object.assign(p, { size: R(4, 7), damp: R(0.5, 0.75) });
  }
  if ((g.family ?? g.id) === 'nudisco') {
    // a round, popping bass, chords as open as the filter lets them be
    if (m.type === 'drums') Object.assign(p, { kickTune: R(46, 56), kickDrive: R(0.05, 0.2), hatTone: R(0.5, 0.75), clapLevel: R(0.75, 0.9), prob: R(0, 0.1), variation: R(0.1, 0.3) });
    if (m.type === 'bass') Object.assign(p, { density: R(0.75, 0.88), decay: R(0.1, 0.22), envAmt: R(0.45, 0.75) });
    if (m.type === 'pad') Object.assign(p, { voicing: rng.pick(['seventh', 'seventh', 'ninth']), wave: rng.pick(['saw', 'square']), octave: rng.pick([3, 4]), attack: 0.01, release: R(0.14, 0.32), cutoff: Math.round(rng.range(2600, 5500)), chorus: R(0.3, 0.6), space: R(0.15, 0.35), level: R(0.38, 0.48) });
    if (m.type === 'lowpass') Object.assign(p, { cutoff: Math.round(rng.range(1600, 2600)), res: R(2, 6) });
    if (m.type === 'reverb') Object.assign(p, { size: R(1.4, 2.4), mix: R(0.2, 0.32) });
    if (m.type === 'duck') Object.assign(p, { depth: R(0.35, 0.6) });
    if (m.type === 'lead') p.cutoff = Math.round(rng.range(2500, 6000));
  }
  if ((g.family ?? g.id) === 'triphop') {
    // a tired drummer, a bass that lets its notes ring, dark ninths
    if (m.type === 'drums') Object.assign(p, { prob: 0.05, variation: R(0.1, 0.25), kickTune: R(42, 52), kickDrive: R(0.15, 0.35), hatTone: R(0.2, 0.45), hatLevel: R(0.5, 0.65), snareLevel: R(0.6, 0.75) });
    if (m.type === 'bass') Object.assign(p, { density: R(0.7, 0.85), prob: 0, decay: R(0.4, 0.8) });
    if (m.type === 'pad') Object.assign(p, { voicing: rng.pick(['seventh', 'ninth', 'ninth']), wave: rng.pick(['triangle', 'triangle', 'saw']), octave: 3, attack: R(0.05, 0.3), release: R(0.8, 2), cutoff: Math.round(rng.range(700, 1700)), level: R(0.4, 0.5) });
    if (m.type === 'lead') Object.assign(p, { octave: 4, cutoff: Math.round(rng.range(900, 2400)) });
    if (m.type === 'delay') Object.assign(p, { time: rng.pick(['0.75', '1']), feedback: R(0.35, 0.5), tone: R(1500, 2800) });
    if (m.type === 'reverb') Object.assign(p, { size: R(2, 3.5), damp: R(0.5, 0.7) });
  }
  if (isHardstyle(g)) {
    // everything at full weight, every time: nothing is dropped, nothing is polite
    if (m.type === 'hardkick') Object.assign(p, hardKick(rng, Number(p.pitch)));
    if (m.type === 'drums') Object.assign(p, { prob: 0, variation: R(0.05, 0.15), density: 0.95, kickTune: R(44, 52), kickDecay: R(0.6, 0.8), kickDrive: 1, hatTone: R(0.4, 0.7) });
    if (m.type === 'drumseq') Object.assign(p, { prob: 0, variation: R(0.05, 0.15), density: 0.95 });
    if (m.type === 'bass') Object.assign(p, { prob: 0, density: 0.95, cutoff: R(g.bassCutoff[0], g.bassCutoff[1]), drive: R(g.bassDrive[0], g.bassDrive[1]), decay: R(0.25, 0.45) });
    if (m.type === 'lead') Object.assign(p, { prob: 0, density: 0.95, variation: 0, octave: 4, wave2: 'saw', detune: R(6, 11), cutoff: R(4500, 9000), res: R(0, 2), modDepth: 0, fmAmt: 0 });
    if (m.type === 'pad') Object.assign(p, { wave: 'saw', octave: 3, cutoff: R(2000, 4500), voicing: 'triad' });
    if (m.type === 'distortion') Object.assign(p, { mode: rng.pick(['hard', 'fuzz', 'tube']), drive: R(0.55, 0.9), tone: R(3500, 7000), mix: R(0.75, 1) });
    if (m.type === 'duck') Object.assign(p, { depth: R(0.85, 1), release: R(0.13, 0.2) });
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
