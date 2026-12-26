// The channel strips of the mixer: what each part, the rest and each rack own of the rack's sound, where that sound leaves them, and the
// `strip` nodes the engine gets there (native/core/src/modules/Strip.h). A strip that nothing leaves is only a meter.
import { REST, SOUNDS, faderOfKit, isKit, outputs, reach, restOf, soundCables, soundingTracks, soundsOf, voicesOf, hasRest } from './audible';
import { SPECS } from './moduleSpecs';
import { automationValueAt } from './automation';
import { CHANNEL_RANGE, DELAY_TIME, FX, FX_RANGE, MASTER, STRIP, channelOf, channelState, fxState, type Range } from './strips';
import { deskOf } from './parts';
import type { Cable, ChannelState, MixerFx, ModuleState, ModuleType, ParamValue, Patch, PortRef } from './types';
import { byWiring } from './wiring';

export { CHANNEL_RANGE, FX, FX_RANGE, STRIP, channelState, fxState } from './strips';

const DELAY_TIMES = ['0.25', '0.5', '0.75', '1', '1.5', '2'];

const keysOf = <T extends object>(o: T) => Object.keys(o) as (keyof T)[];
/** The settings within their ranges and without the neutral ones; `raw` may be anything. */
function clean<K extends string>(raw: unknown, range: Record<K, Range>): Partial<Record<K, number>> {
  const from = (typeof raw === 'object' && raw !== null ? raw : {}) as Record<string, unknown>;
  const out: Partial<Record<K, number>> = {};
  for (const k of keysOf(range)) {
    const v = from[k];
    if (typeof v !== 'number' || !Number.isFinite(v)) continue;
    const [lo, hi, neutral] = range[k];
    const n = Math.min(hi, Math.max(lo, v));
    if (n !== neutral) out[k] = n;
  }
  return out;
}
export const cleanChannel = (raw: unknown): Partial<ChannelState> => clean(raw, CHANNEL_RANGE);
export function cleanFx(raw: unknown): Partial<MixerFx> {
  const time = String((raw as Partial<MixerFx> | undefined)?.dlyTime);
  return { ...clean(raw, FX_RANGE), ...(DELAY_TIMES.includes(time) && time !== DELAY_TIME ? { dlyTime: time } : {}) };
}

type Mixer = NonNullable<Patch['mixer']>;
/** The mixer with some of it replaced; what is neutral is left out of the file. */
export function mixerWith(m: Patch['mixer'], part: Partial<Mixer>): Mixer {
  const { off = [], solo = [], channels = {}, fx = {} } = { ...m, ...part };
  return { off, solo, ...(Object.keys(channels).length ? { channels } : {}), ...(Object.keys(fx).length ? { fx } : {}) };
}
/** Sets some knobs of a channel or of the shared effects (`fx`). `set` null: all neutral. */
export function withChannel(m: Patch['mixer'], id: string, set: Record<string, ParamValue> | null): Mixer {
  if (id === FX) return mixerWith(m, { fx: set ? cleanFx({ ...m?.fx, ...set }) : {} });
  const { [id]: old, ...channels } = m?.channels ?? {};
  const next = set ? cleanChannel({ ...old, ...set }) : {};
  return mixerWith(m, { channels: Object.keys(next).length ? { ...channels, [id]: next } : channels });
}
/** Only the channels that fit (those of parts that are gone fall away). */
export function keepChannels(m: Patch['mixer'], keep: (id: string) => boolean): Patch['mixer'] {
  return m?.channels && Object.keys(m.channels).some((id) => !keep(id)) ? mixerWith(m, { channels: Object.fromEntries(Object.entries(m.channels).filter(([id]) => keep(id))) }) : m;
}
/** The mixer of a patch whose modules or cables changed. What is gone leaves it, and a solo ends when what it lets through makes no sound any
 *  more: nothing would be heard, and no button would be there to end it. (Off may stay: it silences nothing else.) */
export function settleMixer(p: Patch): Patch {
  const m = p.mixer;
  if (!m) return p;
  const ids = new Set(p.modules.map((x) => x.id));
  const racks = new Set(rackIds(p).map((r) => `rack:${r}`));
  const there = (id: string) => ids.has(id) || id === REST || racks.has(id);
  const heard = m.solo.length ? new Set([...soundingTracks(p).map((x) => x.id), ...(hasRest(p) ? [REST] : []), ...racks]) : ids;
  const off = m.off.filter(there);
  const solo = m.solo.filter((id) => heard.has(id));
  const kept = keepChannels(m, there)!;
  if (kept === m && off.length === m.off.length && solo.length === m.solo.length) return p;
  return { ...p, mixer: mixerWith(kept, { off, solo }) };
}
/** The channels of copied parts and racks are copied too. */
export function copyChannels(m: Patch['mixer'], copies: Map<string, string>): Patch['mixer'] {
  const more = Object.entries(m?.channels ?? {}).flatMap(([id, c]) => (copies.has(id) ? [[copies.get(id)!, c]] : []));
  return more.length ? mixerWith(m, { channels: { ...m!.channels, ...Object.fromEntries(more) } }) : m;
}

/** What a rack is called: the first one is not in `racks`, its name is kept beside them. */
export const rackName = (p: Pick<Patch, 'racks' | 'firstRack'>, id: string): string => (id === 'main' ? p.firstRack || 'Rack 1' : p.racks?.find((r) => r.id === id)?.name ?? 'Rack');

export const rackIds = (p: Pick<Patch, 'racks'>): string[] => ['main', ...(p.racks ?? []).map((r) => r.id)];
const rackKey = (m: ModuleState | undefined) => `rack:${m?.rack ?? 'main'}`;

/** Every channel's knobs with the neutral ones filled in, by `strip:<channel>`. */
export function channelValues(p: Patch): Record<string, ChannelState | MixerFx> {
  const ids = [...soundingTracks(p).map((m) => m.id), REST, ...rackIds(p).map((r) => `rack:${r}`)];
  return { ...Object.fromEntries(ids.map((id) => [STRIP + id, channelState(p, id)])), [STRIP + FX]: fxState(p) };
}

/** The knob that is the level of a part: its own, the MASTER of its mixer when it is made of several modules, or what its voices share. */
export function faderOf(p: Patch, m: ModuleState): { id: string; param: string } | null {
  if (isKit(m)) return faderOfKit(p, m) ?? null;
  const desk = deskOf(p, m);
  if (desk) return { id: desk.id, param: 'master' };
  return SOUNDS.includes(m.type) ? { id: m.id, param: 'level' } : null;
}

/** An output of a channel that something else hears: `cables` leave it. `head`: it counts for the meter and the sends, because its sound gets to
 *  an output without a shared reverb or delay on the way. A send into one of those would count the same sound twice. */
export interface Exit {
  from: PortRef;
  cables: Cable[];
  head: boolean;
}
export interface Channel {
  id: string;
  owned: ReadonlySet<string>;
  /** heads first */
  exits: Exit[];
}

const ROOMS: readonly ModuleType[] = ['reverb', 'delay', 'fourheads', 'graincloud', 'stairwell', 'bigair', 'warmwash', 'cloudlab'];

/** The parts and the rest, each with its modules: what makes its sound, and the effects that only it feeds. A voice that two of them play
 *  belongs to the first; a Bass behind another part's gate stays its own channel. */
export const channelsOf = byWiring((p): Channel[] => {
  const sound = soundCables(p);
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const seeds = new Map<string, ReadonlySet<string>>();
  const owner = new Map<string, string>();
  const claim = (id: string, ids: ReadonlySet<string>) => {
    seeds.set(id, ids);
    for (const x of ids) if (!owner.has(x)) owner.set(x, id);
  };
  const tracks = soundingTracks(p);
  const parts = new Set(tracks.filter((m) => SOUNDS.includes(m.type)).map((m) => m.id));
  for (const m of tracks) if (parts.has(m.id)) claim(m.id, soundsOf(p, m));
  for (const m of tracks) if (!parts.has(m.id)) claim(m.id, voicesOf(p, m));
  if (hasRest(p)) claim(REST, restOf(p));

  const into = new Map<string, string[]>();
  for (const c of sound) into.set(c.to.module, [...(into.get(c.to.module) ?? []), c.from.module]);
  for (let grew = true; grew; ) {
    grew = false;
    for (const [id, from] of into) {
      const own = owner.get(from[0]);
      if (!own || owner.has(id) || ['output', 'masterin', 'masterout'].includes(byId.get(id)!.type) || from.some((x) => owner.get(x) !== own)) continue;
      owner.set(id, own);
      grew = true;
    }
  }

  // (a cable that ends before an output only drives something, like an envelope follower: no exit)
  const heard = reach(outputs(p), sound, true);
  const dry = reach(outputs(p), sound.filter((c) => !ROOMS.includes(byId.get(c.from.module)!.type)), true);
  return [...seeds.keys()].map((id) => {
    const owned = new Set([...owner].filter(([, o]) => o === id).map(([x]) => x));
    const exits = new Map<string, Exit>();
    for (const c of sound) {
      const to = owner.get(c.to.module);
      if (!owned.has(c.from.module) || to === id || !heard.has(c.to.module)) continue;
      if (to && !parts.has(id) && seeds.get(to)!.has(c.from.module)) continue; // an oscillator two parts gate: each has its own gate behind it
      const key = `${c.from.module}\n${c.from.port}`;
      const e = exits.get(key);
      if (e) e.cables.push(c);
      else exits.set(key, { from: c.from, cables: [c], head: true });
    }
    const all = [...exits.values()];
    for (const e of all) e.head = e.cables.some((c) => dry.has(c.to.module));
    if (!all.some((e) => e.head)) {
      // (all of it runs into a room: the last of the way there)
      const inside = sound.filter((c) => owned.has(c.from.module) && owned.has(c.to.module));
      for (const e of all) {
        const on = reach([e.from.module], inside);
        e.head = !all.some((x) => x.from.module !== e.from.module && on.has(x.from.module));
      }
    }
    return { id, owned, exits: [...all.filter((e) => e.head), ...all.filter((e) => !e.head)] };
  });
});

/** A node the mixer puts into the engine's patch; it is no module of the rack. */
export interface StripNode {
  id: string;
  type: 'strip' | 'reverb' | 'delay';
  params: Record<string, ParamValue>;
}
export interface StripOptions {
  /** live playback: a strip for every channel and rack, or there is nothing to read its meter from */
  taps?: boolean;
  /** strips (stripsInUse) that stay in the signal although they are neutral now, so that they can glide there */
  keep?: ReadonlySet<string>;
}
/** A node that makes a channel's knobs heard: its strip, or one of its sends (`rack`: whose level the send follows). */
export interface Turned {
  channel: string;
  node: string;
  send?: 'reverb' | 'delay';
  rack?: string;
}
/** A lane as the engine gets it, in 16ths from the start of the song. */
export interface EngineLane {
  module: string;
  param: string;
  points: { step: number; v: number; hold: boolean }[];
}
const SENDS = ['reverb', 'delay'] as const;
const sendKey = (fx: string, id: string) => `send:${fx}:${id}`;

/** What the mixer changes: the channels with a strip in the signal, and their sends. The strip of the only rack has no place on screen: it is out. */
export function stripsInUse(p: Pick<Patch, 'mixer' | 'racks' | 'song'>): Set<string> {
  const out = new Set<string>();
  // what the song turns is in the signal all the time, also where it stands at neutral
  if (p.song.enabled) for (const l of p.song.automation ?? []) {
    const id = channelOf(l.module);
    if (id === null || id === FX || id === MASTER || !l.points.length || (id.startsWith('rack:') && !p.racks?.length)) continue;
    if (l.param === 'reverb' || l.param === 'delay') out.add(sendKey(l.param, id)).add(`bus:${l.param}`);
    else out.add(id);
  }
  for (const [id, c] of Object.entries(p.mixer?.channels ?? {})) {
    if (id.startsWith('rack:') && !p.racks?.length) continue;
    const { reverb, delay, midfreq, ...rest } = c;
    if (Object.keys(cleanChannel(rest)).length) out.add(id);
    if (reverb) out.add(sendKey('reverb', id)).add('bus:reverb');
    if (delay) out.add(sendKey('delay', id)).add('bus:delay');
  }
  return out;
}

/** How much louder than usual the compressor listens: the fader of a part comes before its strip and must not change how it is squeezed. */
function sensOf(p: Patch, id: string): number {
  const m = p.modules.find((x) => x.id === id);
  const fader = m && faderOf(p, m);
  const at = fader && p.modules.find((x) => x.id === fader.id);
  const usual = at && SPECS[at.type].params.find((d) => d.id === fader!.param)?.def;
  const now = at?.params[fader!.param];
  return typeof usual === 'number' && typeof now === 'number' && now > 0 ? Math.min(50, Math.max(0.05, usual / now)) : 1;
}

/** Puts the strips, the sends and the shared effects into the cables (`cut`: those the mixer's off and solo took out). Without taps, and
 *  with every channel neutral, the cables stay as they are. */
export function insertStrips(p: Patch, cut: ReadonlySet<string>, opts: StripOptions = {}): { cables: Cable[]; nodes: StripNode[]; turned: Turned[] } {
  const turned: Turned[] = [];
  const open = cut.size ? p.cables.filter((c) => !cut.has(c.id)) : p.cables;
  const use = new Set([...stripsInUse(p), ...(opts.keep ?? [])]);
  if (!opts.taps && !use.size) return { cables: open, nodes: [], turned };

  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const heard = reach(outputs(p), soundCables({ modules: p.modules, cables: open }), true);
  const nodes: StripNode[] = [];
  const more: Cable[] = [];
  const buses = new Set<string>();
  const plug = (from: PortRef, to: PortRef): Cable => ({ id: `${from.module}.${from.port}>${to.module}`, from, to });
  const outOf = (module: string): PortRef => ({ module, port: 'out' });
  const strip = (id: string, inline: boolean, of: string, sens: number) => {
    const { reverb: _r, delay: _d, ...knobs } = channelState(p, of);
    nodes.push({ id, type: 'strip', params: inline ? { ...knobs, sens } : {} });
    if (inline) turned.push({ channel: of, node: id });
  };
  /** `sources`: the strips the sound for the sends comes from, `live` those of them that are heard. */
  const sends = (id: string, sources: string[], live: string[], gain: number, rack?: string) => {
    for (const fx of SENDS) {
      const key = sendKey(fx, id);
      if (!use.has(key) || !sources.length) continue;
      nodes.push({ id: key, type: 'strip', params: { gain: live.length ? channelState(p, id)[fx] * gain : 0, fade: true } });
      if (live.length) turned.push({ channel: id, node: key, send: fx, ...(rack ? { rack } : {}) });
      for (const s of live.length ? live : sources) more.push(plug(outOf(s), { module: key, port: 'in' }));
      more.push(plug(outOf(key), { module: `bus:${fx}`, port: 'in' }));
      buses.add(fx);
    }
  };
  const sending = (id: string) => SENDS.some((fx) => use.has(sendKey(fx, id)));

  const via = new Map<Cable, string>(); // cables that now come out of a strip
  const feeds = new Map<string, Cable>(); // ... and what goes into it
  for (const ch of channelsOf(p)) {
    const inline = use.has(ch.id);
    if (!opts.taps && !inline && !sending(ch.id)) continue;
    const heads: string[] = [];
    const live: string[] = [];
    ch.exits.forEach((e, i) => {
      const id = STRIP + ch.id + (i ? `#${i}` : '');
      const left = e.cables.filter((c) => !cut.has(c.id));
      const sounds = left.some((c) => heard.has(c.to.module));
      strip(id, inline, ch.id, inline ? sensOf(p, ch.id) : 1);
      const feed = plug(e.from, { module: id, port: 'in' });
      if (inline && left.length) {
        for (const c of left) via.set(c, id);
        feeds.set(id, feed);
      } else if (sounds) more.push(feed);
      if (e.head) heads.push(id);
      if (e.head && sounds) live.push(id);
    });
    if (opts.taps && heads.length > 1) {
      nodes.push({ id: `meter:${ch.id}`, type: 'strip', params: {} });
      for (const s of live) more.push(plug(outOf(s), { module: `meter:${ch.id}`, port: 'in' }));
    }
    const rack = ch.exits.length ? rackKey(byId.get(ch.exits[0].from.module)) : '';
    sends(ch.id, heads, live, p.racks?.length ? channelState(p, rack).gain : 1, rack);
  }
  let cables = !via.size
    ? open
    : open.flatMap((c) => {
        const id = via.get(c);
        if (!id) return [c];
        const feed = feeds.get(id);
        feeds.delete(id);
        return [...(feed ? [feed] : []), { ...c, from: outOf(id) }];
      });

  for (const r of rackIds(p)) {
    const key = `rack:${r}`;
    const inline = !!p.racks?.length && use.has(key);
    const out = p.modules.find((m) => m.type === 'output' && rackKey(m) === key);
    if (!out || (!opts.taps && !inline && !sending(key))) continue;
    const id = STRIP + key;
    const to = { module: id, port: 'in' };
    strip(id, inline, key, 1);
    const into = cables.filter((c) => c.to.module === out.id);
    if (inline) cables = cables.flatMap((c) => (c === into[0] ? [{ ...c, to }, plug(outOf(id), { module: out.id, port: 'in' })] : c.to.module === out.id ? [{ ...c, to }] : [c]));
    else for (const c of into) more.push(plug(c.from, to));
    if (p.racks?.length) sends(key, [id], into.length ? [id] : [], 1);
  }

  const main = p.modules.find((m) => m.type === 'output');
  const fx = fxState(p);
  for (const b of SENDS) {
    if (!main || !(buses.has(b) || opts.keep?.has(`bus:${b}`))) continue; // (one that is kept rings out after the part that sent to it is gone)
    nodes.push(
      b === 'reverb'
        ? { id: 'bus:reverb', type: 'reverb', params: { size: fx.revSize, damp: fx.revDamp, predelay: fx.revPre, mix: 1, stereo: 'stereo' } }
        : { id: 'bus:delay', type: 'delay', params: { time: fx.dlyTime, feedback: fx.dlyFeedback, tone: fx.dlyTone, pingpong: true, mix: 1, stereo: 'stereo' } },
      { id: `return:${b}`, type: 'strip', params: { gain: b === 'reverb' ? fx.revLevel : fx.dlyLevel } },
    );
    more.push(plug(outOf(`bus:${b}`), { module: `return:${b}`, port: 'in' }), plug(outOf(`return:${b}`), { module: main.id, port: 'in' }));
  }
  return { cables: [...cables, ...more], nodes, turned };
}

/** What a lane of the shared effects turns in the engine. */
const FX_NODES: Record<string, [node: string, param: string]> = {
  revDamp: ['bus:reverb', 'damp'], revPre: ['bus:reverb', 'predelay'], revLevel: ['return:reverb', 'gain'], dlyFeedback: ['bus:delay', 'feedback'], dlyTone: ['bus:delay', 'tone'], dlyLevel: ['return:delay', 'gain'],
};
/** The song's lanes with those of the mixer's knobs put on the nodes that make them heard. A send comes from before the strip of its rack, so it
 *  follows the level of the rack too. */
export function turnNodes(p: Pick<Patch, 'mixer' | 'racks'>, lanes: readonly EngineLane[], turned: readonly Turned[]): EngineLane[] {
  const out: EngineLane[] = [];
  const own = new Map<string, EngineLane>();
  for (const l of lanes) {
    const id = channelOf(l.module);
    if (id === null || id === MASTER) out.push(l); // (the master is no node: the engine knows its lanes by their name)
    else own.set(`${id}\n${l.param}`, l);
  }
  if (!own.size) return out;
  for (const [param, [module, knob]] of Object.entries(FX_NODES)) {
    const l = own.get(`${FX}\n${param}`);
    if (l) out.push({ ...l, module, param: knob });
  }
  for (const t of turned) {
    if (!t.send) {
      for (const [key, l] of own) if (key.startsWith(`${t.channel}\n`) && l.param !== 'reverb' && l.param !== 'delay') out.push({ ...l, module: t.node });
      continue;
    }
    const send = own.get(`${t.channel}\n${t.send}`);
    const rack = p.racks?.length && t.rack ? own.get(`${t.rack}\ngain`) : undefined;
    if (!send && !rack) continue;
    const a = send?.points ?? [{ step: 0, v: channelState(p, t.channel)[t.send], hold: false }];
    const b = rack?.points ?? [{ step: 0, v: p.racks?.length && t.rack ? channelState(p, t.rack).gain : 1, hold: false }];
    out.push({ module: t.node, param: 'gain', points: times(a, b) });
  }
  return out;
}

type LanePoints = EngineLane['points'];
/** Two curves multiplied. Where one of them stands still the other keeps its shape; else every eighth is worked out. */
function times(a: LanePoints, b: LanePoints): LanePoints {
  if (a.length === 1) return b.map((x) => ({ ...x, v: x.v * a[0].v }));
  if (b.length === 1) return a.map((x) => ({ ...x, v: x.v * b[0].v }));
  const steps = new Set([...a, ...b].map((x) => x.step));
  const [from, to] = [Math.min(...steps), Math.max(...steps)];
  for (let s = Math.ceil(from / 2) * 2; s < to; s += 2) steps.add(s);
  const [la, lb] = [a, b].map((l) => ({ points: l.map((x) => ({ bar: x.step / 16, v: x.v, ...(x.hold ? { hold: true as const } : {}) })) }));
  return [...steps].sort((x, y) => x - y).map((step) => ({ step, v: automationValueAt(la, step)! * automationValueAt(lb, step)!, hold: true }));
}
