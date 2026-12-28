// The balance of a generated rack: which knob sets the level of which role, and what to do to those knobs once the app
// has listened to the roles one by one (native/app/EngineAudition.cpp).
//
//  - mixKnobs: the level knobs of a rack and the role each belongs to;
//  - mixStems: how to hear one role alone (which knobs go to zero, which modules are still needed);
//  - balance / trim: decibels per role from the measured loudness, always within bounds;
//  - applyMix: writes those decibels to the knobs. Locked modules keep theirs.
// Everything here is a pure function of its arguments.
import { SPECS } from '../moduleSpecs';
import { alongside, deskOf, isDesk } from '../parts';
import type { Genre } from '../genres';
import type { ModuleState, ModuleType, Patch } from '../types';

export type MixRole = 'kick' | 'snare' | 'hats' | 'perc' | 'bass' | 'lead' | 'pad' | 'atmos' | 'rumble';
export const MIX_ROLES: MixRole[] = ['kick', 'snare', 'hats', 'perc', 'bass', 'lead', 'pad', 'atmos', 'rumble'];
/** Decibels per role, and for the whole rack. */
export type MixGains = Partial<Record<MixRole | 'all', number>>;

export interface MixKnob {
  module: string;
  param: string;
  role: MixRole;
  locked: boolean;
}

const ROLE_OF: Partial<Record<ModuleType, MixRole>> = {
  kick: 'kick', hardkick: 'kick', deepkick: 'kick',
  snare: 'snare', clap: 'snare', asnare: 'snare', aclap: 'snare',
  hat: 'hats', metal: 'hats',
  perc: 'perc', fmdrum: 'perc', perc4: 'perc',
  bass: 'bass', acid: 'bass',
  lead: 'lead', vco: 'lead', robottalk: 'lead',
  pad: 'pad',
  noise: 'atmos', drone: 'atmos', osc: 'atmos', weather: 'atmos',
};
/** A kick that is only heard through a reverb is the rumble under the real one (generate/rumble.ts). */
function roleOf(p: Patch, m: ModuleState): MixRole | undefined {
  const role = ROLE_OF[m.type];
  if (role !== 'kick') return role;
  const outs = p.cables.filter((c) => c.from.module === m.id && isAudio(m.type, c.from.port, 'out'));
  return outs.length === 1 && p.modules.find((x) => x.id === outs[0].to.module)?.type === 'reverb' ? 'rumble' : role;
}
const DRUM_KNOBS: [string, MixRole][] = [['kickLevel', 'kick'], ['snareLevel', 'snare'], ['clapLevel', 'snare'], ['hatLevel', 'hats'], ['ohhLevel', 'hats'], ['percLevel', 'perc']];

const isAudio = (t: ModuleType, port: string, dir: 'in' | 'out') => SPECS[t].ports.some((p) => p.id === port && p.dir === dir && p.type === 'audio');
const num = (m: ModuleState, k: string, d = 0) => (typeof m.params[k] === 'number' ? (m.params[k] as number) : d);
const r3 = (n: number) => Math.round(n * 1000) / 1000;

/** The module whose LEVEL sets how loud a source is: its own, or that of a distortion only it runs through (turning the source
 *  down instead would change how hard the distortion is driven), or the mixer of a part made of several modules (its MASTER). */
export function fader(p: Patch, src: ModuleState): ModuleState {
  const desk = deskOf(p, src);
  if (desk) return throughDrive(p, desk);
  return throughDrive(p, src);
}
/** The name of that level knob. */
export const faderKnob = (m: ModuleState): 'level' | 'master' => (isDesk(m) ? 'master' : 'level');

function throughDrive(p: Patch, src: ModuleState): ModuleState {
  let at = src;
  let found = src;
  for (let hops = 0; hops < 8; hops++) {
    const outs = p.cables.filter((c) => c.from.module === at.id && isAudio(at.type, c.from.port, 'out'));
    if (outs.length !== 1) break;
    const next = p.modules.find((m) => m.id === outs[0].to.module);
    if (!next || next.type === 'output' || ['mixer', 'mix8', 'mix16', 'stereomix'].includes(next.type)) break;
    if (p.cables.filter((c) => c.to.module === next.id && isAudio(next.type, c.to.port, 'in')).length !== 1) break;
    if (next.type === 'distortion' && next.locked === src.locked) found = next;
    at = next;
  }
  return found;
}

/** Every level knob that makes up the balance, outside the master chain. A source at zero (the riser, which only its automation opens) is
 *  not part of it. */
export function mixKnobs(p: Patch): MixKnob[] {
  const out: MixKnob[] = [];
  // what plays along with a Bass or Lead is behind that part's mixer
  const along = alongside(p);
  for (const m of p.modules) {
    if (m.rack === 'master' || along.has(m.id)) continue;
    if (m.type === 'drums') {
      for (const [param, role] of DRUM_KNOBS) out.push({ module: m.id, param, role, locked: m.locked });
      continue;
    }
    const role = roleOf(p, m);
    if (!role || num(m, 'level') <= 0) continue;
    const f = fader(p, m);
    if (out.some((k) => k.module === f.id && k.role === role)) continue; // (two parts on one mixer)
    out.push({ module: f.id, param: faderKnob(f), role, locked: m.locked });
  }
  return out;
}

export interface MixStem {
  role: MixRole;
  /** some of it is locked: heard, but its level is not ours to change */
  locked: boolean;
  /** knobs to turn to zero */
  mute: [string, string][];
  /** the modules this role needs */
  keep: string[];
}

export function mixStems(p: Patch): MixStem[] {
  const knobs = mixKnobs(p);
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  return MIX_ROLES.filter((role) => knobs.some((k) => k.role === role)).map((role) => {
    const mute = knobs.filter((k) => k.role !== role);
    const own = new Set(knobs.filter((k) => k.role === role).map((k) => k.module));
    const silent = new Set(mute.filter((k) => !own.has(k.module)).map((k) => k.module));
    for (const m of p.modules) if (ROLE_OF[m.type] && num(m, 'level') <= 0) silent.add(m.id);
    // back from the output, past everything that is silent now (its notes and gates may still be needed)
    const keep = new Set(p.modules.filter((m) => m.type === 'output').map((m) => m.id));
    const todo = [...keep];
    while (todo.length) {
      const to = todo.pop()!;
      for (const c of p.cables) {
        if (c.to.module !== to || keep.has(c.from.module)) continue;
        const from = byId.get(c.from.module);
        if (!from || (silent.has(from.id) && isAudio(from.type, c.from.port, 'out'))) continue;
        keep.add(from.id);
        todo.push(from.id);
      }
    }
    return { role, locked: knobs.some((k) => k.role === role && k.locked), mute: mute.map((k): [string, string] => [k.module, k.param]), keep: [...keep] };
  });
}

/** What the app measured of one role alone. */
export interface StemLevel {
  role: MixRole;
  locked: boolean;
  /** loudness while it plays, LUFS */
  lufs: number;
}

/** Where each role sits, in LU against the kick. */
type Balance = Record<MixRole, number>;
const CLUB: Balance = { kick: 0, snare: -9.5, hats: -8, perc: -14, bass: -3.2, lead: -10.5, pad: -13, atmos: -21, rumble: -11 };
const BALANCE: Record<string, Partial<Balance>> = {
  ambient: { kick: -5, snare: -14, hats: -18, perc: -14, bass: -4, lead: -6, pad: -2, atmos: -11 },
  dub: { snare: -9, hats: -15, bass: -2, lead: -7.5, pad: -9.5, atmos: -20 },
  acid: { bass: -2.5, lead: -12, rumble: -12 },
  industrial: { bass: -4.5, rumble: -14 },
  detroit: { bass: -2.2, lead: -12, pad: -15, perc: -15 },
  berlin: { bass: -2.8, pad: -14, perc: -15 },
  minimal: { lead: -11, pad: -14, atmos: -18 },
  melodic: { lead: -7, pad: -8 },
  proghouse: { lead: -7, pad: -9 },
  trance: { lead: -6, pad: -8 },
  hardstyle: { snare: -6.5, hats: -8, perc: -15, bass: -5, lead: -3.5, pad: -10 },
  hardtechno: { hats: -8, perc: -15, bass: -10, lead: -8, pad: -15, rumble: -9 },
  deephouse: { hats: -8.5, pad: -8 },
  techhouse: { hats: -8.5, bass: -2, lead: -11, pad: -16 },
  hardgroove: { hats: -9, perc: -8.5, bass: -4, lead: -14, pad: -17 },
  house: { hats: -8.5, pad: -8.5, lead: -11 },
  psytrance: { snare: -12, hats: -10, bass: -2, lead: -9, atmos: -19 },
  dubtechno: { kick: -1, snare: -13, hats: -15, perc: -16, bass: -3, pad: -3, atmos: -18 },
  dubstep: { kick: -1.5, snare: -2.5, hats: -9.5, perc: -15, bass: 0, pad: -13, atmos: -19 },
  nudisco: { kick: 0, snare: -6.5, hats: -8, perc: -12, bass: -2.5, lead: -9, pad: -7, atmos: -22 },
  triphop: { kick: -2, snare: -0.5, hats: -11, perc: -14, bass: -3, lead: -10.5, pad: -9, atmos: -22 },
  krautrock: { kick: 0.5, snare: -3.5, hats: -16, perc: -8.5, bass: -2, lead: 0, pad: -5, atmos: -22 },
  electro: { snare: -5, bass: -4, lead: -9, pad: -14 },
  synthpop: { snare: -5, lead: -6, pad: -9 },
  italo: { snare: -6, lead: -7, pad: -9 },
  dnb: { snare: -2.5, hats: -6.5, perc: -8.5, bass: -0.5, lead: -4, pad: -10.5 },
  ukg: { snare: -2.5, hats: -6.5, perc: -8.5, bass: -1.5, lead: -4.5, pad: -9 },
};
export const roleTarget = (role: MixRole, family: string): number => BALANCE[family]?.[role] ?? CLUB[role];
/** How far the style wants a role from where most club tracks have it. */
export const roleOffset = (role: MixRole, family: string): number => roleTarget(role, family) - CLUB[role];

/** No role is moved further than this from where the generator put it. */
export const MAX_ROLE_DB = 9;
export const MAX_ALL_DB = 9;
const LOUDNESS = -14;
const clamp = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v));
const r1 = (n: number) => Math.round(n * 10) / 10;
const sumDb = (list: number[]) => 10 * Math.log10(list.reduce((s, x) => s + Math.pow(10, x / 10), 1e-12));

/** Gains that bring the measured roles to the balance of the style and the whole to the wanted loudness. Four fifths of the way: a
 *  take keeps some of its own character. Locked parts set the reference instead of moving. */
export function balance(levels: StemLevel[], g: Genre): MixGains {
  const heard = levels.filter((l) => Number.isFinite(l.lufs) && l.lufs > -60);
  if (!heard.length) return {};
  const want = Object.fromEntries(MIX_ROLES.map((r) => [r, roleTarget(r, g.family ?? g.id)])) as Balance;
  const fixed = heard.filter((l) => l.locked);
  const total = sumDb(heard.map((l) => want[l.role]));
  // where the kick's level goes: from the parts that cannot move, or from the wanted loudness
  const zero = fixed.length ? fixed.reduce((s, l) => s + l.lufs - want[l.role], 0) / fixed.length : LOUDNESS - total;
  const gains: MixGains = {};
  for (const l of heard) {
    if (l.locked) continue;
    const off = zero + want[l.role] - l.lufs;
    gains[l.role] = r1(clamp(off * 0.8, -MAX_ROLE_DB, MAX_ROLE_DB));
  }
  return gains;
}

/** The last correction, after hearing the whole rack through the master: towards the wanted loudness. */
export function trim(gains: MixGains, lufs: number, anyLocked = false): MixGains {
  if (anyLocked || !Number.isFinite(lufs) || lufs < -60) return gains;
  return { ...gains, all: r1(clamp((gains.all ?? 0) + LOUDNESS - lufs, -MAX_ALL_DB, MAX_ALL_DB)) };
}

const KIT_LANES = DRUM_KNOBS.map(([k]) => k);

/** The one source that runs into this effect (through a kit's mixer: the first voice, its kick), if there is just one way back. */
function sourceOf(p: Patch, id: string): ModuleState | undefined {
  let at = p.modules.find((m) => m.id === id);
  for (let hops = 0; at && hops < 8; hops++) {
    if (ROLE_OF[at.type] || at.type === 'drums' || isDesk(at)) return at;
    const ins = p.cables.filter((c) => c.to.module === at!.id && isAudio(at!.type, c.to.port, 'in'));
    const from = at.type === 'mixer' ? ins.find((c) => c.to.port === 'in1') : ins.length === 1 ? ins[0] : undefined;
    at = from && p.modules.find((m) => m.id === from.from.module);
  }
  return undefined;
}

/** Turns level knobs by decibels, never past the end of their travel. What a knob has no room for goes to the next one behind it: the drum
 *  machine's LEVEL for its lanes, the mixer channel for a voice that runs into one, the channels of a part's own mixer. */
export function turnKnobs(p: Patch, by: (k: MixKnob, m: ModuleState) => number): Patch {
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const change = new Map<string, Record<string, number>>();
  const set = (id: string, param: string, v: number) => change.set(id, { ...change.get(id), [param]: v });
  for (const k of mixKnobs(p)) {
    const m = byId.get(k.module)!;
    const db = by(k, m);
    if (!db || !Number.isFinite(db)) continue;
    const want = num(m, k.param, 0.5) * Math.pow(10, clamp(db, -MAX_ROLE_DB - MAX_ALL_DB, MAX_ROLE_DB + MAX_ALL_DB) / 20);
    set(m.id, k.param, want);
    if (m.type === 'drums' || want <= 1) continue;
    if (isDesk(m)) {
      // the mixer of a part: its channels take what MASTER has no room for
      for (const c of new Set(p.cables.filter((x) => x.to.module === m.id).map((x) => x.to.port))) set(m.id, c.replace('in', 'level'), num(m, c.replace('in', 'level'), 0.8) * want);
      continue;
    }
    const outs = p.cables.filter((c) => c.from.module === m.id && isAudio(m.type, c.from.port, 'out'));
    const desk = outs.map((c) => ({ to: byId.get(c.to.module), port: c.to.port })).find((x) => x.to?.type === 'mixer' && !x.to.locked && /^in[1-6]$/.test(x.port));
    if (desk) set(desk.to!.id, desk.port.replace('in', 'level'), num(desk.to!, desk.port.replace('in', 'level'), 0.8) * want);
  }
  for (const [id, params] of change) {
    const m = byId.get(id)!;
    if (m.type !== 'drums') continue;
    // a lane that would pass full scale: the machine's own LEVEL takes it, the other lanes give way
    const lanes = KIT_LANES.map((k) => params[k] ?? num(m, k, 0.5));
    const over = Math.max(1, ...lanes);
    KIT_LANES.forEach((k, i) => (params[k] = lanes[i] / over));
    params.level = num(m, 'level', 0.85) * over;
  }
  // a bit crusher has steps of a fixed size: the quieter what it gets, the finer they must be for the same crunch
  for (const c of p.modules) {
    if (c.type !== 'bitcrusher' || c.locked || c.rack === 'master') continue;
    const src = sourceOf(p, c.id);
    const lead = src && mixKnobs(p).find((k) => k.module === src.id); // (the kick, for a drum machine)
    const now = lead && change.get(src.id)?.[lead.param];
    if (!now) continue;
    const m = byId.get(src.id)!;
    const was = num(m, lead.param, 0.5) * (m.type === 'drums' ? num(m, 'level', 0.85) : 1);
    const is = Math.min(1, now) * (m.type === 'drums' ? Math.min(1, change.get(src.id)!.level) : 1);
    change.set(c.id, { bits: clamp(Math.round(num(c, 'bits', 8) - Math.log2(is / was)), 1, 16) });
  }
  const knobs = (id: string) => Object.fromEntries(Object.entries(change.get(id)!).map(([k, v]) => [k, k === 'bits' ? v : r3(clamp(v, 0, 1))]));
  return { ...p, modules: p.modules.map((m) => (change.has(m.id) ? { ...m, params: { ...m.params, ...knobs(m.id) } } : m)) };
}

/** Applies the gains of the auto-mix. Only knobs of unlocked modules move. */
export function applyMix(p: Patch, gains: MixGains): Patch {
  // (noise has no tune to be heard: brought up to where an atmosphere sits it is hiss, so it may only be turned down)
  const own = (k: MixKnob, m: ModuleState) => (m.type === 'noise' ? Math.min(0, gains[k.role] ?? 0) : gains[k.role] ?? 0);
  const q = turnKnobs(p, (k, m) => (k.locked || m.locked ? 0 : own(k, m) + (gains.all ?? 0)));
  // a source that rests at zero (the riser) follows the whole rack through its automation
  const all = Math.pow(10, (gains.all ?? 0) / 20);
  const riser = new Set(p.modules.filter((m) => m.rack !== 'master' && !m.locked && ROLE_OF[m.type] && m.type !== 'drums' && num(m, 'level') <= 0).map((m) => m.id));
  if (!q.song.automation || !riser.size || all === 1) return q;
  const automation = q.song.automation.map((l) => (riser.has(l.module) && l.param === 'level' ? { ...l, points: l.points.map((pt) => ({ ...pt, v: r3(clamp(pt.v * all, 0, 1)) })) } : l));
  return { ...q, song: { ...q.song, automation } };
}
