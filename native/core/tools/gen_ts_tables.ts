// Regenerate the TS reference tables: npx vite-node native/core/tools/gen_ts_tables.ts > native/core/tests/gen_ts_tables.h
import { SCALES, chordDegrees, degreeToMidi, midiToHz, midiToDegree, scaleLength, degreeToSemis } from '../../../src/core/theory';
import { chordRootAt } from '../../../src/core/semantics';
import { Rng } from '../../../src/core/rng';
import { NoteRuntime } from '../../../src/engine/modules/noteRuntime';
import { LeadModule } from '../../../src/engine/modules/lead';
import { BassModule } from '../../../src/engine/modules/bass';
import { SequencerModule, LfoModule } from '../../../src/engine/modules/control';
import { generateLead, generateSequence } from '../../../src/core/generate/melodic';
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
// sequencer: the real SequencerModule.onClock per mode; Math.random() is an Rng stream (step weights are
// rounded to float, as native Step.w, so stepFires sees the same numbers)
out.push('struct SeqNote { int tick; double time; int midi; double vel, dur; bool slide, acc; };');
out.push('struct SeqCase { const char* name; int key; const char* scale; int prog[4]; int progN; int bpc; const char* mode;');
out.push('  int octave; double density, prob, evolve, gate, groove; unsigned seed; int length; EvStep steps[32]; int nNotes; const SeqNote* notes; double next; };');
const seqCases: [string, string, number, number, number, string, number[], number, number, number, number, number, number, number, number][] = [
  // name, mode, length, range, key, scale, prog, bpc, octave, density, prob, evolve, gate, groove, seed
  ['melodic', 'melodic', 16, 7, 9, 'minor', [0, 5, 3, 4], 1, 3, 0.55, 0.25, 0.3, 0.6, 0.3, 21],
  ['melodic32', 'melodic', 32, 14, 2, 'dorian', [0, 6, 2, 4], 2, 4, 0.8, 0.5, 1, 1.5, 0.6, 22],
  ['rhythmic', 'rhythmic', 12, 5, 0, 'minorPent', [0, 3], 1, 2, 0.7, 0.4, 0.6, 0.3, 0, 23],
  ['drums', 'drums', 8, 7, 9, 'minor', [0, 5, 3, 4], 1, 3, 0.6, 0.3, 0.5, 0.6, 0.5, 24],
  ['plain', 'melodic', 16, 7, 9, 'minor', [0, 5, 3, 4], 1, 3, 1, 0, 0, 0.6, 0, 25],
];
const evs = (st: any) => `{${st.w},${st.deg},${st.oct},${st.len},${st.acc},${st.slide}}`;
const seqPattern = (seed: number, length: number, range: number, mode: string) => {
  const pat = generateSequence(new Rng(seed * 7 + 1), length, range, mode);
  for (const st of pat.steps) st.w = Math.fround(st.w);
  return pat;
};
const mkEnv = (patch: any, emitNote: (f: string, p: string, ev: NoteEvent) => void): any => ({
  ctx: fakeCtx, noise: fake(), masterInput: fake(), patch: () => patch, chordRoot: (g: number) => chordRootAt(patch.harmony, g),
  emitNote, activity: () => {}, sourceStarted: () => {}, emitClock: () => {},
});
for (const [name, mode, length, range, key, scale, prog, bpc, octave, density, prob, evolve, gate, groove, seed] of seqCases) {
  const pat = seqPattern(seed, length, range, mode);
  const patch: any = { key, scale, groove, harmony: { progression: prog, barsPerChord: bpc } };
  const notes: { tick: number; ev: NoteEvent }[] = [];
  let cur = -1;
  const m = new SequencerModule('seq', mkEnv(patch, (_f, _p, ev) => notes.push({ tick: cur, ev })));
  m.update({ id: 'seq', type: 'sequencer', params: { ...defaultParams('sequencer'), mode, length: String(length), range, octave, density, prob, evolve, gate }, pattern: pat } as any);
  const r = new Rng(seed);
  const orig = Math.random;
  Math.random = () => r.next();
  for (let k = 0; k < 96; k++) {
    cur = k;
    m.onClock({ index: k, globalStep: k, time: 1 + k * dur16, dur: dur16 });
  }
  Math.random = orig;
  const pr = [...prog, 0, 0, 0, 0].slice(0, 4);
  out.push(`inline const SeqNote kSeqNotes_${name}[] = {` + notes.map((n) => `{${n.tick},${fmt(n.ev.time)},${n.ev.midi},${fmt(n.ev.vel)},${fmt(n.ev.dur)},${!!n.ev.slide},${!!n.ev.accent}}`).join(',') + '};');
  out.push(`inline const SeqCase kSeq_${name} = { "${name}", ${key}, "${scale}", {${pr.join(',')}}, ${prog.length}, ${bpc}, "${mode}", ${octave}, ${density}, ${prob}, ${evolve}, ${gate}, ${groove}, ${seed}, ${length}, {${pat.steps.map(evs).join(',')}}, ${notes.length}, kSeqNotes_${name}, ${fmt(r.next())} };`);
}
out.push('inline const SeqCase* const kSeqCases[] = {' + seqCases.map((c) => `&kSeq_${c[0]}`).join(',') + '};');

// sequencer -> lead / bass over note cables (Engine.ts emitNote): what the targets play and re-emit on nout.
// Deterministic (density 1, prob 0, evolve 0, groove 0), so independent of the random streams.
{
  const patch: any = { key: 9, scale: 'minor', groove: 0, harmony: { progression: [0, 5, 3, 4], barsPerChord: 1 } };
  const pat = seqPattern(31, 16, 7, 'melodic');
  const got: Record<string, NoteEvent[]> = { seq: [], led: [], bas: [] };
  const mods: Record<string, any> = {};
  const routes: Record<string, string[]> = { seq: ['led', 'bas'] };
  const env = mkEnv(patch, (f, _p, ev) => {
    got[f].push(ev);
    for (const t of routes[f] ?? []) mods[t].onNote('note', ev);
  });
  mods.seq = new SequencerModule('seq', env);
  mods.led = new LeadModule('led', env);
  mods.bas = new BassModule('bas', env);
  mods.seq.update({ id: 'seq', type: 'sequencer', params: { ...defaultParams('sequencer'), density: 1, prob: 0, evolve: 0, gate: 0.6, octave: 3 }, pattern: pat } as any);
  mods.led.update({ id: 'led', type: 'lead', params: { ...defaultParams('lead'), octave: 5 } } as any);
  mods.bas.update({ id: 'bas', type: 'bass', params: { ...defaultParams('bass'), octave: 2 } } as any);
  for (let k = 0; k < 64; k++) mods.seq.onClock({ index: k, globalStep: k, time: 1 + k * dur16, dur: dur16 });
  out.push('struct RouteNote { double time; int midi; double vel, dur; };');
  out.push(`inline const EvStep kRouteSteps[16] = {${pat.steps.map(evs).join(',')}};`);
  for (const id of ['seq', 'led', 'bas'])
    out.push(`inline const RouteNote kRoute_${id}[] = {` + got[id].map((e) => `{${fmt(e.time)},${e.midi},${fmt(e.vel)},${fmt(e.dur)}}`).join(',') + `}; inline const int kRouteN_${id} = ${got[id].length};`);
}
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
// effects part 1: shaperCurve per mode (DistortionModule) and the real bitcrusher worklet process()
{
  const { shaperCurve } = await import('../../../src/engine/synth/util');
  const f9 = (x: number) => Number(x.toPrecision(9)).toString();
  out.push('struct ShaperCase { const char* mode; int modeId; double drive; double c[33]; }; // c[k] = curve[min(64k, 2047)]');
  out.push('inline const ShaperCase kShaperCases[] = {');
  for (const [mode, id] of [['soft', 0], ['hard', 1], ['fold', 2], ['bogus', 0]] as const)
    for (const drive of [0, 0.4, 1]) {
      const c = shaperCurve(drive, mode as any);
      const v = Array.from({ length: 33 }, (_, k) => f9(c[Math.min(64 * k, 2047)]));
      out.push(`  { "${mode}", ${id}, ${drive}, {${v.join(',')}} },`);
    }
  out.push('};');

  const { readFileSync } = await import('node:fs');
  const src = readFileSync(new URL('../../../src/engine/worklets/bitcrusher.js', import.meta.url), 'utf8');
  let Proc: any;
  new Function('AudioWorkletProcessor', 'registerProcessor', src)(class {}, (_n: string, c: any) => (Proc = c));
  const Q = 128, NQ = 5, N = Q * NQ;
  const input = new Float32Array(N);
  for (let i = 0; i < N; i++)
    input[i] = i % 7 === 0 ? ((i % 33) - 16) / 32 : 0.95 * Math.sin(i * 0.05) + 0.03 * Math.sin(i * 0.71); // dyadic: rounding halves
  out.push(`inline const double kCrushIn[${N}] = {` + Array.from(input, f9).join(',') + '};');
  out.push(`struct CrushCase { double q[${NQ}][3]; double out[${N}]; }; // per quantum {bits, down, mix}`);
  out.push('inline const CrushCase kCrushCases[] = {');
  const cases: number[][][] = [
    [[8, 4, 0.5]], [[1, 1, 1]], [[5, 3, 1]], [[16, 1, 0.25]], [[3.5, 7, 0.8]], [[4, 40, 1]], [[2, 2.5, 1]],
    [[8, 4, 1], [2, 5, 1], [6, 64, 0.5], [1, 1, 1], [12, 3, 0.3]],
  ];
  for (const cs of cases) {
    const p = new Proc();
    const res = new Float32Array(N);
    const sched = Array.from({ length: NQ }, (_, k) => cs[Math.min(k, cs.length - 1)]);
    for (let k = 0; k < NQ; k++) {
      const o = [new Float32Array(Q), new Float32Array(Q)];
      const [bits, down, mix] = sched[k];
      p.process([[input.subarray(k * Q, (k + 1) * Q)]], [o], { bits: Float32Array.of(bits), down: Float32Array.of(down), mix: Float32Array.of(mix) });
      res.set(o[0], k * Q);
    }
    out.push(`  { {${sched.map((s) => `{${s.join(',')}}`).join(',')}}, {` + Array.from(res, f9).join(',') + '} },');
  }
  out.push('};');
}
out.push('} // namespace gen');
console.log(out.join('\n'));
