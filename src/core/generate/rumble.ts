// The rumble of a techno kick: a second, soft kick on the same beats that nobody hears as one. It only feeds a short dark
// reverb; what comes back is cut to the bottom, tuned to the key and ducked by every kick, so it fills the room between them.
import type { Genre } from '../genres';
import { createModule, estimateHeight, newId } from '../patch';
import type { Rng } from '../rng';
import type { DrumPattern, ModuleState, ModuleType, Patch } from '../types';

const CHANCE: Record<string, number> = { berlin: 0.75, industrial: 0.65, hardtechno: 0.85, hardgroove: 0.25, detroit: 0.5, acid: 0.65 };

/** Does this take get one? (Asked before the rack is filled up, which leaves room for it.) */
export const wantsRumble = (g: Genre, rng: Rng): boolean => rng.chance(CHANCE[g.family ?? g.id] ?? 0);

/** The root of the key, or its fifth, where a kick sits: 36 to 52 Hz. */
export function kickPitch(key: number): number {
  let hz = 440 * Math.pow(2, (key - 9) / 12) / 16;
  while (hz < 36) hz *= 2;
  while (hz >= 72) hz /= 2;
  return Math.round((hz > 52.5 ? hz * 0.75 : hz) * 10) / 10;
}

export function addRumble(p: Patch, rng: Rng): Patch {
  const main = p.modules.filter((m) => m.rack !== 'master');
  const out = main.find((m) => m.type === 'output');
  const clock = main.find((m) => m.type === 'clock');
  if (!out || !clock) return p;
  const seq = main.find((m) => m.type === 'drumseq');
  const drums = seq ?? main.find((m) => m.type === 'drums' && !m.locked);
  const kick = (drums?.pattern as DrumPattern | undefined)?.lanes?.kick;
  if (!drums || !kick) return p;
  const four = kick.w.every((w, s) => s % 4 !== 0 || w > 0.5);
  if (!seq && !four) return p; // nothing in the rack sends the kicks of a drum machine: only those on every beat can be doubled
  const y = Math.max(...main.map((m) => m.y + estimateHeight(m.type))) + 60;
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 100) / 100;
  const add = (type: ModuleType, x: number, params: ModuleState['params']): ModuleState => {
    const m = createModule(type, x, y);
    return { ...m, params: { ...m.params, ...params }, ...(out.rack ? { rack: out.rack } : {}) };
  };
  const hz = kickPitch(p.key);
  const beat = seq ?? add('euclid', 40, { steps: 4, pulses: 1, rotate: 0, prob: 1 });
  const soft = add('deepkick', 250, { tune: hz, sweep: R(0, 0.08), pdecay: 0.02, decay: R(0.5, 0.75), click: 0, drive: R(0.1, 0.3), level: 0.8 });
  const room = add('reverb', 460, { size: R(0.7, 1.3), damp: R(0.6, 0.85), predelay: R(0.005, 0.03), mix: 1 });
  const cut = add('lowpass', 660, { cutoff: Math.round(rng.range(85, 125)), res: R(1, 4) });
  const duck = add('duck', 840, { depth: R(0.85, 1), release: R(0.12, 0.2), every: '1', shape: R(0.4, 0.7) });
  const cable = (a: ModuleState, ap: string, b: ModuleState, bp: string) => ({ id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });
  const hit = seq ? 'bd' : 'hit';
  const cables = [cable(beat, hit, soft, 'trig'), cable(soft, 'out', room, 'in'), cable(room, 'out', cut, 'in'), cable(cut, 'out', duck, 'in'), cable(beat, hit, duck, 'trig'), cable(duck, 'out', out, 'in')];
  if (!seq) cables.unshift(cable(clock, 's16', beat, 'clk'));
  // the kick itself is tuned with it
  const kicks = new Set(seq ? p.cables.filter((c) => c.from.module === seq.id && c.from.port === 'bd').map((c) => c.to.module) : [drums.id]);
  const modules = p.modules.map((m) => {
    if (!kicks.has(m.id) || m.locked) return m;
    const knob = m.type === 'drums' ? 'kickTune' : m.type === 'hardkick' ? 'pitch' : 'tune';
    return knob in m.params ? { ...m, params: { ...m.params, [knob]: Math.max(m.type === 'drums' ? 36 : 35, hz) } } : m;
  });
  return { ...p, modules: [...modules, ...(seq ? [] : [beat]), soft, room, cut, duck], cables: [...p.cables, ...cables] };
}
