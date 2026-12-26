// What the mixer's off and solo leave to be heard. A Drums, Bass, Lead or Pad module has a level that can be turned down on
// the way to the engine; everything else that sounds in a rack (a kit of separate drum modules, a noise, an oscillator)
// has none, so its sound is taken off the cables that carry it instead. Clock, gates, notes and modulation keep running.
import { SPECS, portDef } from './moduleSpecs';
import { canLead, desks, voiceOfPart } from './parts';
import { SONG_TRACK_TYPES } from './song';
import { REST } from './strips';
import type { Cable, ModuleState, ModuleType, Patch } from './types';
import { byWiring, type Wired } from './wiring';


/** Drum machines whose sound is made by the modules their gates play. */
export const isKit = (m: ModuleState): boolean => m.type === 'drumseq';

/** The inputs through which a sound is heard (not a side chain or a carrier, which only shape another one). */
const HEARD = /^(in\d*|inr|voice)$/;

const typesOf = (p: Wired) => new Map(p.modules.map((m) => [m.id, m.type]));

/** The cables that carry sound that is heard. */
export const soundCables = byWiring((p): Cable[] => {
  const type = typesOf(p);
  return p.cables.filter((c) => {
    const [a, b] = [type.get(c.from.module), type.get(c.to.module)];
    return a !== undefined && b !== undefined && HEARD.test(c.to.port) && portDef(a, c.from.port, 'out')?.type === 'audio';
  });
});

// (asked at the call: patch.ts, song.ts and this file import each other)
const isTrack = (t: ModuleType): boolean => SONG_TRACK_TYPES.includes(t);
/** Parts that sound by themselves; the other players have others sound for them. */
export const SOUNDS: readonly string[] = ['drums', 'bass', 'lead', 'pad'];

/** The modules that sound when a sequencer plays: what its gates and notes reach, by way of envelopes and the like. A gate that opens
 *  another sound (a VCA) takes that sound along; one that ducks another sound does not. Parts of their own are left out. */
export function voicesOf(p: Wired, player: ModuleState): ReadonlySet<string> {
  const known = voiceCache(p);
  const had = known.get(player.id);
  if (had) return had;
  const out = findVoices(p, player);
  known.set(player.id, out);
  return out;
}
const voiceCache = byWiring(() => new Map<string, ReadonlySet<string>>());
function findVoices(p: Wired, player: ModuleState): Set<string> {
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const sound = soundCables(p);
  const out = new Set<string>();
  const seen = new Set([player.id]);
  for (const at of seen) {
    const from = byId.get(at)!;
    for (const c of p.cables) {
      const m = c.from.module === at ? byId.get(c.to.module) : undefined;
      if (!m || seen.has(m.id) || m.type === 'duck' || isTrack(m.type)) continue;
      const kind = portDef(from.type, c.from.port, 'out')?.type;
      if (kind !== 'gate' && kind !== 'note' && from.type !== 'adsr') continue;
      if (SPECS[m.type].ports.some((x) => x.dir === 'out' && x.type === 'audio')) for (const id of reach([m.id], sound, true)) out.add(id);
      else seen.add(m.id);
    }
  }
  return out;
}

/** A part that makes no sound itself: a drum machine, a Euclid rhythm, an acid sequencer. */
const isPlayer = (m: ModuleState): boolean => isTrack(m.type) && !SOUNDS.includes(m.type);

/** All that makes the sound of a part. */
export function soundsOf(p: Wired, m: ModuleState): ReadonlySet<string> {
  if (!SOUNDS.includes(m.type)) return voicesOf(p, m);
  return new Set([m.id, ...(canLead(m) ? voiceOfPart(p, m) : [])]);
}

/** The sources that belong to no part: a noise, a drone. */
export const restOf = byWiring((p): ReadonlySet<string> => {
  const sound = soundCables(p);
  const own = new Set(p.modules.filter((m) => isTrack(m.type)).flatMap((m) => [...soundsOf(p, m)]));
  const heard = reach(outputs(p), sound, true);
  const fed = new Set(sound.map((c) => c.to.module));
  return new Set(p.modules.filter((m) => heard.has(m.id) && !own.has(m.id) && !fed.has(m.id) && m.type !== 'output' && m.type !== 'masterin' && m.type !== 'masterout').map((m) => m.id));
});

/** The parts an export can write one by one: those that sound, and what belongs to none. */
export { REST };
const sounding = byWiring((p) => new Set(p.modules.filter((m) => SOUNDS.includes(m.type) || (isTrack(m.type) && voicesOf(p, m).size > 0)).map((m) => m.id)));
export const soundingTracks = (p: Wired): ModuleState[] => {
  const ids = sounding(p);
  return p.modules.filter((m) => ids.has(m.id));
};
export const hasRest = (p: Wired): boolean => restOf(p).size > 0;

export const outputs = (p: Wired) => p.modules.filter((m) => m.type === 'output' || m.type === 'masterout').map((m) => m.id);

/** The knob that sets the level of a whole kit: the last mixer on the way of its voices that nothing else plays into, or without one
 *  the last distortion (its LEVEL comes after the drive). None when a voice has a way out past it (then it is the gain of its strip). */
export function faderOfKit(p: Wired, kit: ModuleState): { id: string; param: string } | undefined {
  const voices = voicesOf(p, kit);
  const sound = soundCables(p);
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const own = reach(voices, sound);
  const only = (id: string): boolean => [...reach([id], sound, true)].every((x) => own.has(x));
  const ends = outputs(p);
  const all = (id: string): boolean => {
    const past = reach(voices, sound.filter((c) => c.from.module !== id));
    return !ends.some((o) => past.has(o));
  };
  const last = (fits: (m: ModuleState) => boolean) => [...reach([...voices].slice(0, 1), sound)].filter((id) => fits(byId.get(id)!) && only(id) && all(id)).pop();
  const mixer = last((m) => m.type === 'mixer' && m.params.part !== true);
  if (mixer) return { id: mixer, param: 'master' };
  const drive = last((m) => m.type === 'distortion');
  return drive ? { id: drive, param: 'level' } : undefined;
}

/** `from` and all that is reached over the cables, nearest first; `back` goes against the signal. */
export function reach(from: Iterable<string>, cables: Cable[], back = false): Set<string> {
  const seen = new Set(from);
  for (const at of seen) for (const c of cables) if ((back ? c.to : c.from).module === at) seen.add((back ? c.from : c.to).module); // (a Set also visits what is added on the way)
  return seen;
}

/** The cables the mixer's off and solo take the sound from. */
export function silentCables(p: Pick<Patch, 'modules' | 'cables' | 'mixer'>): Set<string> {
  const off = new Set(p.mixer?.off);
  const solo = new Set(p.mixer?.solo);
  const cut = new Set<string>();
  if (!off.size && !solo.size) return cut;
  const sound = soundCables(p);
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const rack = (id: string) => `rack:${byId.get(id)?.rack ?? 'main'}`;
  const isOut = (id: string) => byId.get(id)?.type === 'output';
  const chain = reach(p.modules.filter((m) => m.type === 'masterin').map((m) => m.id), sound);

  // a rack that is off: nothing leaves it
  for (const c of sound) if (!chain.has(c.from.module) && off.has(rack(c.from.module)) && (isOut(c.to.module) || rack(c.to.module) !== rack(c.from.module))) cut.add(c.id);

  // a player that is off: its voices are, unless another one that is on plays them too (a Bass behind a gate has its own switch)
  const players = p.modules.filter(isPlayer);
  if (players.some((k) => off.has(k.id))) {
    const playing = new Set([...players.filter((k) => !off.has(k.id)).flatMap((k) => [...voicesOf(p, k)]), ...p.modules.filter((m) => SOUNDS.includes(m.type)).flatMap((m) => [...soundsOf(p, m)])]);
    for (const k of players) if (off.has(k.id)) for (const id of voicesOf(p, k)) if (!playing.has(id)) for (const c of sound) if (c.from.module === id) cut.add(c.id);
  }
  if (off.has(REST)) for (const id of restOf(p)) for (const c of sound) if (c.from.module === id) cut.add(c.id);

  if (solo.size) {
    // what plays: the soloed parts with all that makes their sound, and the racks soloed as a whole
    const keep = new Set<string>();
    for (const m of p.modules) {
      if (solo.has(rack(m.id)) && !chain.has(m.id)) keep.add(m.id);
      if (solo.has(m.id)) for (const id of soundsOf(p, m)) keep.add(id);
    }
    if (solo.has(REST)) for (const id of restOf(p)) keep.add(id);
    // ... and the effects it runs through, where all else that comes in is taken out
    const live = reach(keep, sound);
    for (const c of sound) if (!live.has(c.from.module) && !chain.has(c.from.module) && (live.has(c.to.module) || isOut(c.to.module))) cut.add(c.id);
  }
  return cut;
}

/** The modules none of whose sound is heard any more, because all their cables were cut. */
export function silentModules(p: Pick<Patch, 'modules' | 'cables' | 'mixer'>): Set<string> {
  const cut = silentCables(p);
  if (!cut.size) return new Set();
  const sound = soundCables(p);
  const open = sound.filter((c) => !cut.has(c.id));
  const outs = outputs(p);
  const heard = reach(outs, open, true);
  const before = reach(outs, sound, true);
  const shared = desks(p); // (a part's mixer has its own rule, see quiet.ts)
  return new Set([...before].filter((id) => !heard.has(id) && !shared.has(id)));
}
