// Single voices of a track (kick, snare, clap, hat, perc, atmos): which modules play them, and how to add one with its rhythm.
import { createModule, estimateHeight, newId } from '../patch';
import type { ModuleState, ModuleType, Patch } from '../types';
import type { Rng } from '../rng';
import { getGenre } from '../genres';
import { hardKick, hardTechnoKick, isHardstyle, isHardTechno, tailPitch } from './hardstyle';
import { kickPitch } from './rumble';

export type VoicePart = 'kick' | 'snare' | 'clap' | 'hat' | 'perc' | 'atmos';

const VOICES: Record<VoicePart, ModuleType[]> = {
  kick: ['deepkick', 'hardkick', 'kick'],
  snare: ['asnare', 'snare'],
  clap: ['aclap', 'clap'],
  hat: ['metal', 'hat'],
  perc: ['fmdrum', 'perc', 'perc4'],
  atmos: ['noise', 'drone'],
};

export const voiceOf = (t: ModuleType): VoicePart | null => (Object.keys(VOICES) as VoicePart[]).find((v) => VOICES[v].includes(t)) ?? null;

/** The Euclid rhythms that play these modules and nothing else. */
export function rhythmsOf(p: Patch, voices: ModuleState[]): ModuleState[] {
  const ids = new Set(voices.map((m) => m.id));
  return p.modules.filter((m) => {
    if (m.type !== 'euclid') return false;
    const to = p.cables.filter((c) => c.from.module === m.id);
    return to.length > 0 && to.every((c) => ids.has(c.to.module));
  });
}

/** Keep one voice: its modules, everything that plays them and everything they run through. */
export function soloVoice(p: Patch, voice: VoicePart): Patch {
  const own = p.modules.filter((m) => voiceOf(m.type) === voice).map((m) => m.id);
  const reach = (from: 'from' | 'to') => {
    const seen = new Set(own);
    const other = from === 'from' ? 'to' : 'from';
    for (let grew = true; grew; ) {
      grew = false;
      for (const c of p.cables)
        if (seen.has(c[from].module) && !seen.has(c[other].module)) {
          seen.add(c[other].module);
          grew = true;
        }
    }
    return seen;
  };
  const down = reach('from');
  const up = reach('to');
  const keep = new Set(p.modules.filter((m) => m.type === 'clock' || m.type === 'output' || m.rack === 'master' || down.has(m.id) || up.has(m.id)).map((m) => m.id));
  return { ...p, modules: p.modules.filter((m) => keep.has(m.id)), cables: p.cables.filter((c) => keep.has(c.from.module) && keep.has(c.to.module)) };
}

/** Noise behind a SIEVE as air, not as hiss: without its top, and as loud whatever the sieve lets through (peaks let most of it pass, a
 *  row of notches takes nearly all of the highs away; white is all highs). */
export const airOf = (noise: ModuleState, sieve: ModuleState) => ({
  tone: Math.round(2200 + 2000 * (1 - (Number(sieve.params.freq) - 500) / 2000)),
  level: Math.round(Math.min(0.2, Number(noise.params.level)) * (sieve.params.mode === 'peak' ? 0.35 : 0.8) * (noise.params.colour === 'white' ? 0.6 : 1) * 1000) / 1000,
});

/** Another voice on its own row under the rack: a Euclid rhythm on the clock (none for atmos), the voice, the output. */
export function addVoice(p: Patch, voice: VoicePart, rng: Rng): Patch {
  const main = p.modules.filter((m) => m.rack !== 'master');
  const out = main.find((m) => m.type === 'output');
  if (!out) return p;
  const modules = [...p.modules];
  const cables = [...p.cables];
  const y = Math.max(...main.map((m) => m.y + estimateHeight(m.type))) + 60;
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 100) / 100;
  const add = (type: ModuleType, x: number, params: Record<string, number | string | boolean>): ModuleState => {
    const made = createModule(type, x, y);
    const m: ModuleState = { ...made, ...(out.rack ? { rack: out.rack } : {}), params: { ...made.params, ...params } };
    modules.push(m);
    return m;
  };
  const wire = (a: ModuleState, ap: string, b: ModuleState, bp: string) => cables.push({ id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });

  if (voice === 'atmos') {
    const nz = add('noise', 250, { colour: rng.pick(['pink', 'white']), level: R(0.1, 0.2), pan: R(-0.4, 0.4) });
    const sv = add('sieve', 620, { freq: R(500, 2500), spacing: R(0.35, 0.65), count: rng.int(4, 8), mode: rng.pick(['peak', 'notch']), rate: R(0.03, 0.12), ssweep: R(0.3, 0.7), spread: R(0.5, 0.9), mix: 1 });
    Object.assign(nz.params, airOf(nz, sv));
    wire(nz, 'out', sv, 'in');
    wire(sv, 'out', out, 'in');
    return { ...p, modules, cables };
  }
  // (dubstep: one kick, and the snare on the third beat)
  const g = getGenre(p.genre);
  const half = (g.family ?? g.id) === 'dubstep';
  const back = half ? { steps: 16, pulses: 1, rotate: 8, prob: 1 } : { steps: 8, pulses: 1, rotate: 4, prob: 1 };
  const rhythm: Record<Exclude<VoicePart, 'atmos'>, Record<string, number>> = {
    kick: { steps: 16, pulses: half ? 1 : 4, rotate: 0, prob: 1 },
    snare: back,
    clap: { ...back },
    hat: { steps: 16, pulses: rng.pick([4, 7, 9, 11]), rotate: rng.pick([0, 2, 2]), prob: R(0.88, 1) },
    perc: { steps: rng.pick([7, 9, 11, 13, 16]), pulses: rng.int(3, 5), rotate: rng.int(0, 5), prob: R(0.75, 1) },
  };
  const sound: Record<Exclude<VoicePart, 'atmos'>, [ModuleType, Record<string, number | string | boolean>]> = {
    kick: isHardstyle(getGenre(p.genre)) ? ['hardkick', hardKick(rng, tailPitch(p.key)) as Record<string, number>]
      : isHardTechno(getGenre(p.genre)) ? ['hardkick', hardTechnoKick(rng, kickPitch(p.key)) as Record<string, number>] : ['deepkick', {}],
    snare: ['asnare', { level: R(0.5, 0.65) }],
    clap: ['aclap', { level: R(0.45, 0.6) }],
    hat: ['metal', { metalMode: rng.pick(['closed', 'closed', 'open']), tune: R(0.5, 0.9), decay: R(0.08, 0.3), tone: R(0.6, 0.9), level: R(0.34, 0.46), pan: R(-0.5, 0.5) }],
    perc: ['fmdrum', { level: R(0.35, 0.5), pan: R(-0.6, 0.6) }],
  };
  let clock = main.find((m) => m.type === 'clock');
  if (!clock) clock = add('clock', -120, {});
  const eu = add('euclid', 250, rhythm[voice]);
  const [type, params] = sound[voice];
  const v = add(type, 620, params);
  wire(clock, 's16', eu, 'clk');
  wire(eu, 'hit', v, 'trig');
  wire(v, 'out', out, 'in');
  return { ...p, modules, cables };
}
