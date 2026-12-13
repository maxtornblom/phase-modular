// Regenerate the TS reference tables: npx vite-node native/core/tools/gen_ts_tables.ts > native/core/tests/gen_ts_tables.h
import { SCALES, chordDegrees, degreeToMidi, midiToHz, midiToDegree, scaleLength, degreeToSemis } from '../../../src/core/theory';
import { chordRootAt } from '../../../src/core/semantics';
import { Rng } from '../../../src/core/rng';
import { NoteRuntime } from '../../../src/engine/modules/noteRuntime';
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
out.push('} // namespace gen');
console.log(out.join('\n'));
