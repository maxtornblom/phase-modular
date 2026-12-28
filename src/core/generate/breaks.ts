// The break behind a broken beat: what a sampled drum loop does in drum & bass and garage. A second drummer plays between the snares of
// the drum machine: soft strokes on the snare and a gritty 16th pulse that leans with the swing, both into one overdrive and one
// small room, so they sound like one worn recording. It fills the upper middle, where these styles have their bite, without a louder snare or an EQ.
import type { Genre } from '../genres';
import { isEasyDnb } from './characters';
import { createModule, estimateHeight, newId } from '../patch';
import type { Rng } from '../rng';
import { DRUM_LANES, type DrumPattern, type ModuleState, type ModuleType, type Patch } from '../types';

export const breaks = (g: Genre): boolean => ['dnb', 'ukg', 'triphop'].includes(g.family ?? g.id);

type Hits = [step: number, how: number][];
/** Snare strokes of a bar: the backbeats quiet (the drum machine has them), the ghosts around them. */
const GHOSTS: Record<string, Hits[]> = {
  // after the amen, the think and the funky drummer
  dnb: [
    [[4, 0.8], [7, 0.5], [9, 0.45], [12, 0.8], [15, 0.55]], [[4, 0.8], [7, 0.55], [9, 0.4], [14, 0.75]], [[4, 0.8], [6, 0.35], [9, 0.5], [12, 0.8], [15, 0.45]],
    [[3, 0.4], [4, 0.8], [10, 0.45], [12, 0.8], [13, 0.35]], [[4, 0.8], [7, 0.5], [11, 0.5], [12, 0.8], [14, 0.35]], [[1, 0.35], [4, 0.8], [9, 0.55], [12, 0.8]],
  ],
  ukg: [
    [[4, 0.8], [7, 0.4], [12, 0.8], [15, 0.4]], [[4, 0.8], [9, 0.45], [12, 0.8]], [[4, 0.8], [7, 0.45], [11, 0.35], [12, 0.8]], [[3, 0.4], [4, 0.8], [12, 0.8], [14, 0.4]], [[4, 0.8], [12, 0.8], [13, 0.35], [15, 0.5]],
  ],
  triphop: [[[4, 0.8], [7, 0.35], [9, 0.4], [12, 0.8]], [[4, 0.8], [9, 0.45], [12, 0.8], [15, 0.35]], [[4, 0.8], [10, 0.35], [12, 0.8]]],
};
/** The pulse: which 16ths are leant on. Garage leaves the beat to the kick and skips. */
const PULSE: Record<string, Hits[]> = {
  dnb: [
    [[0, 0.7], [2, 0.8], [3, 0.4], [4, 0.6], [6, 0.8], [8, 0.7], [10, 0.8], [11, 0.4], [12, 0.6], [14, 0.8], [15, 0.45]], [[0, 0.75], [2, 0.6], [4, 0.75], [5, 0.4], [6, 0.6], [8, 0.75], [10, 0.6], [12, 0.75], [13, 0.4], [14, 0.6]],
    [[0, 0.7], [1, 0.35], [2, 0.8], [4, 0.5], [6, 0.8], [7, 0.4], [8, 0.7], [9, 0.35], [10, 0.8], [12, 0.5], [14, 0.8]],
  ],
  ukg: [
    [[2, 0.8], [3, 0.5], [6, 0.8], [7, 0.55], [10, 0.8], [13, 0.5], [14, 0.8], [15, 0.5]], [[1, 0.4], [2, 0.8], [5, 0.4], [6, 0.8], [9, 0.5], [10, 0.8], [14, 0.8], [15, 0.55]], [[2, 0.75], [3, 0.55], [5, 0.4], [6, 0.8], [8, 0.45], [10, 0.75], [11, 0.55], [14, 0.8]],
    [[2, 0.8], [6, 0.7], [7, 0.55], [9, 0.45], [10, 0.8], [14, 0.7], [15, 0.55]],
  ],
  triphop: [
    [[0, 0.6], [2, 0.75], [4, 0.5], [6, 0.75], [7, 0.35], [8, 0.6], [10, 0.75], [12, 0.5], [14, 0.75], [15, 0.35]], [[2, 0.75], [3, 0.35], [6, 0.7], [10, 0.75], [11, 0.35], [14, 0.7]],
  ],
};

/** The characters of drum & bass with room in them have a simpler drummer: [strokes, pulse]. */
const evenly: Hits = [0, 2, 4, 6, 8, 10, 12, 14].map((s) => [s, s % 4 === 2 ? 0.8 : 0.55]);
const EASY: Record<string, [Hits[], Hits]> = {
  calm: [[[[4, 0.7], [12, 0.7]], [[4, 0.7], [7, 0.35], [12, 0.7]], [[4, 0.7], [9, 0.35], [12, 0.7]]], [[2, 0.7], [6, 0.7], [10, 0.7], [14, 0.7]]],
  rolling: [[[[4, 0.8], [7, 0.45], [9, 0.4], [12, 0.8]], [[4, 0.8], [7, 0.45], [12, 0.8], [15, 0.4]]], evenly],
  half: [[[[8, 0.8]], [[8, 0.8], [15, 0.35]], [[6, 0.3], [8, 0.8]]], evenly],
};

export function addBreak(p: Patch, g: Genre, rng: Rng): Patch {
  const fam = g.family ?? g.id;
  const main = p.modules.filter((m) => m.rack !== 'master');
  const out = main.find((m) => m.type === 'output');
  const clock = main.find((m) => m.type === 'clock');
  if (!out || !clock || !main.some((m) => m.type === 'drums' || m.type === 'drumseq')) return p;
  const y = Math.max(...main.map((m) => m.y + estimateHeight(m.type))) + 60;
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 100) / 100;
  const add = (type: ModuleType, x: number, params: ModuleState['params']): ModuleState => {
    const m = createModule(type, x, y);
    return { ...m, params: { ...m.params, ...params }, ...(out.rack ? { rack: out.rack } : {}) };
  };
  const lanes = Object.fromEntries(DRUM_LANES.map((l) => [l, { w: Array(16).fill(0), v: Array(16).fill(0.8) }])) as DrumPattern['lanes'];
  const write = (lane: 'snare' | 'chh', hits: Hits) => hits.forEach(([s, v]) => { lanes[lane].w[s] = v < 0.5 ? 0.85 : 1; lanes[lane].v[s] = v; });
  const easy = isEasyDnb(g) ? EASY[g.character!] : undefined;
  write('snare', rng.pick(easy ? easy[0] : GHOSTS[fam] ?? GHOSTS.dnb));
  write('chh', easy ? easy[1] : rng.pick(PULSE[fam] ?? PULSE.dnb));
  const seq: ModuleState = { ...add('drumseq', 40, { style: fam === 'ukg' ? 'ukg' : fam === 'triphop' ? 'triphop' : easy ? g.drumStyles[0] : 'jungle', density: 0.85, prob: R(0.1, 0.25), variation: easy ? R(0, 0.12) : R(0.25, 0.45) }), pattern: { kind: 'drums', length: 16, lanes } };
  const tight = fam === 'ukg';
  const old = fam === 'triphop'; // (a slower, deeper drum on a record that was played too often)
  const snare = add('asnare', 380, { tune: Math.round(old ? rng.range(170, 215) : rng.range(200, 260)), decay: tight ? R(0.1, 0.18) : R(0.16, 0.28), snappy: R(0.82, 0.95), tone: R(0, 0.1), drop: R(0.1, 0.3), level: 0.42 });
  // sticks on a dull cymbal: a snare that is nearly all wires, very short
  const pulse = add('asnare', 590, { tune: Math.round(rng.range(330, 400)), decay: R(0.05, 0.09), snappy: 1, tone: R(0, 0.12), drop: 0, level: old ? 0.13 : g.character === 'calm' ? 0.15 : 0.26 });
  const worn = add('distortion', 1000, { mode: 'soft', drive: old ? R(0.3, 0.5) : R(0.2, 0.4), tone: Math.round(old ? rng.range(1200, 2000) : rng.range(1700, 2700)), mix: R(0.6, 0.9), level: 0.7 });
  // the small room it was recorded in, which is also what gives it its width: dry in the middle it would sit on the bass
  const booth = add('reverb', 1210, { size: R(0.3, 0.5), damp: R(0.2, 0.4), predelay: 0.004, mix: R(0.38, 0.5), stereo: 'stereo' });
  const cable = (a: ModuleState, ap: string, b: ModuleState, bp: string) => ({ id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });
  return {
    ...p,
    modules: [...p.modules, seq, snare, pulse, worn, booth],
    cables: [...p.cables, cable(clock, 'out', seq, 'clk'), cable(seq, 'sd', snare, 'trig'), cable(seq, 'ch', pulse, 'trig'), cable(snare, 'out', worn, 'in'), cable(pulse, 'out', worn, 'in'), cable(worn, 'out', booth, 'in'), cable(booth, 'out', out, 'in')],
  };
}
