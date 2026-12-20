// MIDI export: the rack's patterns as a Standard MIDI File (format 1, one track per part, drums on channel 10).
// The engine's live randomness (probability extras, bar-to-bar variation) is not part of the file: every step
// that the pattern plays at the module's density is written, with the chord changes of the progression.
import { Rng } from './rng';
import { DRUM_MIDI, chordRootAt, stepFires } from './semantics';
import { SPECS } from './moduleSpecs';
import { chordDegrees, degreeToMidi, scaleLength } from './theory';
import { DRUM_LANES, type ModuleState, type Patch } from './types';

const PPQ = 96;
const STEP_TICKS = PPQ / 4;

interface Note {
  tick: number;
  len: number;
  note: number;
  vel: number;
}

const vlq = (n: number): number[] => {
  const out = [n & 0x7f];
  while ((n >>= 7)) out.unshift((n & 0x7f) | 0x80);
  return out;
};
const u32 = (n: number) => [(n >>> 24) & 255, (n >>> 16) & 255, (n >>> 8) & 255, n & 255];
const ascii = (s: string) => [...s].map((c) => c.charCodeAt(0) & 0x7f);

function chunk(type: string, body: number[]): number[] {
  return [...ascii(type), ...u32(body.length), ...body];
}

function trackChunk(name: string, channel: number, notes: Note[], extra: number[][] = []): number[] {
  const ev: { tick: number; bytes: number[]; order: number }[] = [];
  ev.push({ tick: 0, bytes: [0xff, 0x03, ...vlq(name.length), ...ascii(name)], order: 0 });
  for (const e of extra) ev.push({ tick: 0, bytes: e, order: 0 });
  for (const n of notes) {
    ev.push({ tick: n.tick, bytes: [0x90 | channel, n.note & 127, Math.max(1, Math.min(127, Math.round(n.vel)))], order: 2 });
    ev.push({ tick: n.tick + Math.max(1, n.len), bytes: [0x80 | channel, n.note & 127, 0], order: 1 });
  }
  ev.sort((a, b) => a.tick - b.tick || a.order - b.order);
  const body: number[] = [];
  let t = 0;
  for (const e of ev) {
    body.push(...vlq(e.tick - t), ...e.bytes);
    t = e.tick;
  }
  body.push(0, 0xff, 0x2f, 0x00);
  return chunk('MTrk', body);
}

const num = (m: ModuleState, k: string, def: number) => (typeof m.params[k] === 'number' ? (m.params[k] as number) : def);

/** Notes a module plays over `bars` bars (empty for modules without a pattern). */
export function moduleNotes(p: Patch, m: ModuleState, bars: number, seed = 1): Note[] {
  const pat = m.pattern;
  const rng = new Rng(seed);
  const notes: Note[] = [];
  const density = num(m, 'density', 0.6);
  const total = bars * 16;
  if (pat?.kind === 'drums') {
    for (let g = 0; g < total; g++) {
      const s = g % Math.max(1, pat.length);
      DRUM_LANES.forEach((lane) => {
        const w = pat.lanes[lane].w[s] ?? 0;
        if (stepFires(w, density, 0, rng.next())) notes.push({ tick: g * STEP_TICKS, len: STEP_TICKS / 2, note: DRUM_MIDI[lane], vel: 30 + 97 * (pat.lanes[lane].v[s] ?? 0.8) });
      });
    }
    return notes;
  }
  if (m.type === 'pad') {
    // one held chord per chord change
    const per = 16 * Math.max(1, p.harmony.barsPerChord);
    const oct = num(m, 'octave', 3);
    for (let g = 0; g < total; g += per) {
      const root = chordRootAt(p.harmony, g);
      for (const d of chordDegrees(root, 3)) notes.push({ tick: g * STEP_TICKS, len: Math.min(per, total - g) * STEP_TICKS, note: degreeToMidi(p.key, p.scale, d, oct), vel: 80 });
    }
    return notes;
  }
  if (pat?.kind !== 'notes' || !pat.length) return notes;
  const octave = m.type === 'bass' ? num(m, 'octave', 1) + 1 : num(m, 'octave', m.type === 'lead' ? 4 : 3);
  for (let g = 0; g < total; g++) {
    const st = pat.steps[g % pat.length];
    if (!st || !stepFires(st.w, density, 0, rng.next())) continue;
    let root = chordRootAt(p.harmony, g);
    if (m.type === 'bass' && root > 3) root -= scaleLength(p.scale);
    const note = degreeToMidi(p.key, p.scale, root + st.deg, octave + st.oct);
    notes.push({ tick: g * STEP_TICKS, len: Math.max(1, st.len) * STEP_TICKS - (st.slide ? 0 : 2), note, vel: st.acc ? 118 : 92 });
  }
  return notes;
}

/** The whole rack as a format-1 MIDI file: a tempo track plus one track per part. */
export function patchToMidi(p: Patch, bars: number): Uint8Array {
  const parts = p.modules.filter((m) => m.pattern || m.type === 'pad');
  const usPerBeat = Math.round(60_000_000 / Math.max(1, p.bpm));
  const tempo = trackChunk('PHASE', 0, [], [
    [0xff, 0x51, 0x03, (usPerBeat >> 16) & 255, (usPerBeat >> 8) & 255, usPerBeat & 255],
    [0xff, 0x58, 0x04, 4, 2, 24, 8],
  ]);
  let melodic = 0;
  const tracks = parts.map((m, i) => {
    const ch = m.type === 'drums' || m.type === 'drumseq' ? 9 : melodic++ % 9; // channel 10 is drums only (the drum machine or a split kit's drum sequencer)
    return trackChunk(SPECS[m.type].label, ch, moduleNotes(p, m, bars, i + 1));
  });
  const header = chunk('MThd', [0, 1, 0, tracks.length + 1, (PPQ >> 8) & 255, PPQ & 255]);
  return new Uint8Array([...header, ...tempo, ...tracks.flat()]);
}
