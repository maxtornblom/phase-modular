// Regenerate the TS reference tables: npx vite-node native/core/tools/gen_ts_tables.ts > native/core/tests/gen_ts_tables.h
import { SCALES, chordDegrees, degreeToMidi, midiToHz, midiToDegree, scaleLength, degreeToSemis } from '../../../src/core/theory';
import { chordRootAt } from '../../../src/core/semantics';
import { Rng } from '../../../src/core/rng';
import { NoteRuntime } from '../../../src/engine/modules/noteRuntime';
import { LeadModule } from '../../../src/engine/modules/lead';
import { LfoModule } from '../../../src/engine/modules/control';
import { generateLead } from '../../../src/core/generate/melodic';
import { defaultParams } from '../../../src/core/moduleSpecs';
import type { NoteEvent } from '../../../src/core/types';
const out: string[] = [];
out.push('// Generated from the TS spec (src/core/theory.ts, semantics.ts, engine/modules/noteRuntime.ts) via vite-node.');
out.push('#pragma once');
out.push('namespace gen {');
out.push('struct DegCase { const char* scale; int key, degree, octave, midi, semis, back; };');
out.push('inline const DegCase kDegCases[] = {');
for (const sc of [...Object.keys(SCALES), 'bogus']) for (const key of [0, 9, 11]) for (const deg of [-9, -4, -1, 0, 3, 6, 7, 12]) for (const oct of [1, 2]) {
  const m = degreeToMidi(key, sc, deg, oct);
  out.push(`  { "${sc}", ${key}, ${deg}, ${oct}, ${m}, ${degreeToSemis(sc, deg)}, ${midiToDegree(key, sc, m + (deg & 1), oct)} },`);
}
out.push('};');
out.push('struct LenCase { const char* scale; int n; };');
out.push('inline const LenCase kLenCases[] = {' + [...Object.keys(SCALES), 'bogus'].map((s) => `{"${s}",${scaleLength(s)}}`).join(',') + '};');
out.push('inline const double kHz[][2] = {' + [0, 21, 33, 45, 57, 60, 69, 81, 100, 127, 36.5].map((m) => `{${m},${midiToHz(m).toPrecision(17)}}`).join(',') + '};');
out.push('inline const int kRoots[][4] = {'); // bpc, step, prog-idx-set 0 => [0,5,3,4], expected
for (const bpc of [0, 1, 2, 4]) for (const g of [0, 15, 16, 31, 32, 63, 64, 100, 257]) out.push(`  {${bpc}, ${g}, ${chordRootAt({ progression: [0, 5, 3, 4], barsPerChord: bpc }, g)}, 0},`);
out.push('};');
// evolve parity
const base = { kind: 'notes' as const, length: 16, steps: Array.from({ length: 16 }, (_, i) => ({ w: i % 3 === 0 ? 1 : i % 2 ? 0.5 : 0, deg: i % 5, oct: i % 7 === 0 ? 1 : 0, len: 1 + (i % 2), acc: i % 4 === 0, slide: i % 6 === 1 })) };
out.push('struct EvStep { double w; int deg, oct, len; bool acc, slide; };');
for (const [name, seed, amount] of [['A', 7, 0.6], ['B', 12345, 1], ['C', 99, 0.2]] as const) {
  const r = new Rng(seed);
  const orig = Math.random;
  Math.random = () => r.next();
  const rt = new NoteRuntime();
  rt.sync(base);
  for (let k = 0; k < 40; k++) rt.evolve(amount);
  Math.random = orig;
  out.push(`inline const unsigned kEvolveSeed${name} = ${seed}; inline const double kEvolveAmt${name} = ${amount};`);
  out.push(`inline const EvStep kEvolve${name}[16] = {` + Array.from({ length: 16 }, (_, i) => { const s = rt.step(i)!; return `{${s.w},${s.deg},${s.oct},${s.len},${s.acc},${s.slide}}`; }).join(',') + '};');
  out.push(`inline const double kEvolveNext${name} = ${r.next().toPrecision(17)};`);
}
out.push('inline const EvStep kEvolveBase[16] = {' + base.steps.map((s) => `{${s.w},${s.deg},${s.oct},${s.len},${s.acc},${s.slide}}`).join(',') + '};');

// bass note numbers: the onClock pitch path (chordRootAt -> root shift -> degreeToMidi) over 4 bars
const bdeg = [0, 2, 4, -1, 7, 3, -3, 1, 0, 5, 2, 6, -2, 4, 1, 8];
const boct = bdeg.map((_, i) => (i % 5 === 0 ? 1 : 0));
out.push('inline const int kBassDeg[16] = {' + bdeg.join(',') + '};');
out.push('inline const int kBassOct[16] = {' + boct.join(',') + '};');
out.push('struct BassCase { int key; const char* scale; int prog[4]; int progN; int bpc; int octave; int midi[64]; };');
out.push('inline const BassCase kBassCases[] = {');
for (const [key, scale, prog, bpc, octave] of [[9, 'minor', [0], 2, 1], [0, 'minorPent', [0, 5, 3, 4], 1, 1], [4, 'dorian', [0, 6, 2, 4], 1, 2], [2, 'blues', [3, 4], 2, 0]] as const) {
  const m: number[] = [];
  for (let g = 0; g < 64; g++) {
    const root = chordRootAt({ progression: [...prog], barsPerChord: bpc }, g);
    const r = root > 3 ? root - scaleLength(scale) : root;
    m.push(degreeToMidi(key, scale, r + bdeg[g % 16], octave + 1 + boct[g % 16]));
  }
  const pr = [...prog, 0, 0, 0, 0].slice(0, 4);
  out.push(`  { ${key}, "${scale}", {${pr.join(',')}}, ${prog.length}, ${bpc}, ${octave}, {${m.join(',')}} },`);
}
out.push('};');

// lead: the real LeadModule.onClock driven with a no-op AudioContext; Math.random() is an Rng stream
const fake = (): any => new Proxy(function () {}, { get: (_t, k) => (k === 'then' ? undefined : fake()), set: () => true, apply: () => fake() });
const fakeCtx = new Proxy({}, { get: (_t, k) => (k === 'currentTime' ? 0 : fake()) });
out.push('struct LeadNote { int tick; double time; int midi; double vel, dur; };');
out.push('struct LeadCase { const char* name; int key; const char* scale; int prog[4]; int progN; int bpc; const char* mode; const char* arpDir;');
out.push('  int octave; double density, prob, variation, groove; unsigned seed; EvStep steps[16]; int nNotes; const LeadNote* notes; double next; };');
const leadCases: [string, number, string, number[], number, string, string, number, number, number, number, number, number][] = [
  // name, key, scale, prog, bpc, mode, arpDir, octave, density, prob, variation, groove, seed
  ['melody', 9, 'minor', [0, 5, 3, 4], 1, 'melody', 'up', 4, 1, 0, 0, 0, 11],
  ['cell', 0, 'dorian', [0, 6, 2, 4], 1, 'cell', 'up', 4, 1, 0, 0, 0, 12],
  ['riff', 4, 'minorPent', [0, 3], 2, 'riff', 'up', 3, 0.6, 0.3, 0.5, 0.5, 13],
  ['stab', 2, 'major', [0, 5, 3, 4], 1, 'stab', 'up', 4, 1, 0, 0, 0, 14],
  ['arpUp', 9, 'minor', [0, 5, 3, 4], 1, 'arp', 'up', 4, 1, 0, 0, 0, 15],
  ['arpDown', 7, 'minor', [0, 5, 3, 6], 1, 'arp', 'down', 5, 1, 0, 0, 0, 16],
  ['arpUpDown', 9, 'phrygian', [0, 5], 2, 'arp', 'updown', 4, 0.8, 0.2, 0.3, 0.7, 17],
  ['arpRandom', 1, 'blues', [0, 5, 3, 4], 1, 'arp', 'random', 4, 1, 0, 0, 0.3, 18],
];
const dur16 = 60 / 128 / 4;
const fmt = (x: number) => x.toPrecision(17);
for (const [name, key, scale, prog, bpc, mode, arpDir, octave, density, prob, variation, groove, seed] of leadCases) {
  const pat = generateLead(new Rng(seed * 7 + 1), mode);
  const patch: any = { key, scale, groove, harmony: { progression: prog, barsPerChord: bpc } };
  const notes: { tick: number; ev: NoteEvent }[] = [];
  let cur = -1;
  const env: any = {
    ctx: fakeCtx, patch: () => patch, chordRoot: (g: number) => chordRootAt(patch.harmony, g),
    emitNote: (_f: string, _p: string, ev: NoteEvent) => notes.push({ tick: cur, ev }), activity: () => {}, sourceStarted: () => {}, emitClock: () => {},
  };
  const m = new LeadModule('led', env);
  m.update({ id: 'led', type: 'lead', params: { ...defaultParams('lead'), mode, arpDir, octave, density, prob, variation }, pattern: pat } as any);
  const r = new Rng(seed);
  const orig = Math.random;
  Math.random = () => r.next();
  for (let k = 0; k < 64; k++) {
    cur = k;
    m.onClock({ index: k, globalStep: k, time: 1 + k * dur16, dur: dur16 });
  }
  Math.random = orig;
  const pr = [...prog, 0, 0, 0, 0].slice(0, 4);
  out.push(`inline const LeadNote kLeadNotes_${name}[] = {` + notes.map((n) => `{${n.tick},${fmt(n.ev.time)},${n.ev.midi},${fmt(n.ev.vel)},${fmt(n.ev.dur)}}`).join(',') + '};');
  const steps = pat.steps.map((s) => `{${s.w},${s.deg},${s.oct},${s.len},${s.acc},${s.slide}}`).join(',');
  out.push(`inline const LeadCase kLead_${name} = { "${name}", ${key}, "${scale}", {${pr.join(',')}}, ${prog.length}, ${bpc}, "${mode}", "${arpDir}", ${octave}, ${density}, ${prob}, ${variation}, ${groove}, ${seed}, {${steps}}, ${notes.length}, kLeadNotes_${name}, ${fmt(r.next())} };`);
}
out.push('inline const LeadCase* const kLeadCases[] = {' + leadCases.map((c) => `&kLead_${c[0]}`).join(',') + '};');
// pad chord tones: PadModule.onClock/chord pitch path (chordRootAt -> root shift -> chordDegrees -> degreeToMidi)
const PAD_SIZES: Record<string, number> = { triad: 3, seventh: 4, ninth: 5 };
out.push('struct PadCase { int key; const char* scale; int prog[4]; int progN; int bpc; int octave; const char* voicing; int size; int root[8]; int midi[8][5]; };');
out.push('inline const PadCase kPadCases[] = {');
for (const voicing of ['triad', 'seventh', 'ninth', 'bogus'])
  for (const [key, scale, prog, bpc, octave] of [[9, 'minor', [0, 5, 3, 4], 1, 3], [2, 'dorian', [0, 6, 2, 4], 2, 4], [0, 'minorPent', [3, 4], 1, 2]] as const) {
    const roots: number[] = [];
    const midis: string[] = [];
    for (let bar = 0; bar < 8; bar++) {
      const root = chordRootAt({ progression: [...prog], barsPerChord: bpc }, bar * 16);
      const r = root > 3 ? root - scaleLength(scale) : root;
      const degs = chordDegrees(r, PAD_SIZES[voicing] ?? 4);
      roots.push(r);
      midis.push('{' + [...degs.map((d) => degreeToMidi(key, scale, d, octave)), 0, 0, 0, 0, 0].slice(0, 5).join(',') + '}');
    }
    const pr = [...prog, 0, 0, 0, 0].slice(0, 4);
    out.push(`  { ${key}, "${scale}", {${pr.join(',')}}, ${prog.length}, ${bpc}, ${octave}, "${voicing}", ${PAD_SIZES[voicing] ?? 4}, {${roots.join(',')}}, {${midis.join(',')}} },`);
  }
out.push('};');
// LFO: the real LfoModule driven with a recording AudioContext (src type / frequency / start time, S&H
// setTargetAtTime calls and activity per master step, onGlobal glide); Math.random() is an Rng stream.
{
  const rec: any = {};
  const param = (name: string, v: number) => ({
    value: v,
    cancelScheduledValues: () => {},
    setTargetAtTime: (x: number, t: number, tc: number) => (rec[name] ??= []).push([x, t, tc]),
  });
  const g = globalThis as any; // instanceof targets used by LfoModule
  g.OscillatorNode ??= class {};
  g.ConstantSourceNode ??= class {};
  const node = (extra: any, cls: any = Object) =>
    Object.assign(Object.create(cls.prototype), { connect: (n: any) => n, disconnect: () => {}, start: (t: number) => (rec.start = t), stop: () => {}, ...extra });
  const lctx: any = {
    currentTime: 0.5,
    createGain: () => node({ gain: param('gain', 1) }),
    createAnalyser: () => node({ fftSize: 32, getFloatTimeDomainData: () => {} }),
    createOscillator: () => (rec.osc = node({ type: 'sine', frequency: param('freq', 440) }, g.OscillatorNode)),
    createConstantSource: () => (rec.osc = node({ type: '', offset: param('offset', 1) }, g.ConstantSourceNode)),
  };
  out.push('struct LfoCase { const char* shape; const char* rate; double bpm; const char* type; double freq, start;');
  out.push('  unsigned seed; int nAct; int act[64]; int nSh; double sh[64][2]; double bpm2, glide, glideTc; };');
  out.push('inline const LfoCase kLfoCases[] = {');
  const rates = ['0.25', '0.5', '1', '2', '4', '8', '16', '32'];
  let seed = 100;
  for (const shape of ['sine', 'triangle', 'sawtooth', 'square', 'random', 'bogus'])
    for (const rate of rates)
      for (const bpm of [90, 128, 174]) {
        for (const k of Object.keys(rec)) delete rec[k];
        const patch: any = { bpm };
        const acts: number[] = [];
        let cur = -1;
        const env: any = { ctx: lctx, patch: () => patch, activity: () => acts.push(cur) };
        const m = new LfoModule('lfo', env);
        m.update({ id: 'lfo', type: 'lfo', params: { ...defaultParams('lfo'), shape, rate } } as any);
        m.onStart(1);
        const type = rec.osc.type, freq = rec.osc.frequency?.value ?? 0, start = rec.start;
        const r = new Rng(++seed);
        const orig = Math.random;
        Math.random = () => r.next();
        const d16 = 60 / bpm / 4;
        for (let g = 0; g < 64; g++) {
          cur = g;
          m.onStep({ index: g, globalStep: g, time: 1 + g * d16, dur: d16 });
        }
        Math.random = orig;
        const sh = (rec.offset ?? []).map((c: number[]) => `{${fmt(c[0])},${fmt(c[1])}}`);
        rec.freq = [];
        patch.bpm = bpm * 1.25;
        m.onGlobal();
        const gl = rec.freq[0] ?? [0, 0, 0];
        out.push(`  { "${shape}", "${rate}", ${bpm}, "${type}", ${fmt(freq)}, ${start}, ${seed}, ${acts.length}, {${acts.join(',')}}, ${sh.length}, {${sh.join(',')}}, ${patch.bpm}, ${fmt(gl[0])}, ${gl[2]} },`);
      }
  out.push('};');
}
out.push('} // namespace gen');
console.log(out.join('\n'));
