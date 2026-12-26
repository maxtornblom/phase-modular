// What the parts are called and the order they stand in: the same in the Mixer, in Arrange and in the names of exported files.
import { isKit, voicesOf } from '../core/audible';
import { SPECS } from '../core/moduleSpecs';
import type { ModuleState, ModuleType, Patch } from '../core/types';

/** A rhythm or a sequencer is called after what it plays: "Euclid 3" says nothing, "Toms" does. */
function nameOf(p: Patch, m: ModuleState): string {
  if (m.type === 'drums' || m.type === 'bass' || m.type === 'lead' || m.type === 'pad') return SPECS[m.type].label;
  const ids = voicesOf(p, m);
  const voices = p.modules.filter((x) => ids.has(x.id));
  if (isKit(m)) return voices.length && voices.every((v) => v.type === 'asnare' || v.type === 'snare') ? 'Snares' : voices.length ? 'Drum kit' : SPECS[m.type].label;
  const v = voices[0];
  switch (m.type === 'euclid' ? v?.type : undefined) {
    case 'metal':
    case 'hat': {
      const mode = v.params[v.type === 'metal' ? 'metalMode' : 'mode'];
      return mode === 'ride' ? 'Ride' : mode === 'crash' ? 'Crash' : mode === 'open' ? 'Open hat' : 'Hats';
    }
    case 'perc4':
      return Number(v.params.tune ?? 120) < 170 ? 'Toms' : 'Percussion';
    case 'perc':
    case 'fmdrum':
      return 'Percussion';
    case 'kick':
    case 'deepkick':
    case 'hardkick':
      return 'Low kick';
    case 'clap':
    case 'aclap':
      return 'Claps';
    case 'snare':
    case 'asnare':
      return 'Snares';
    default:
      return SPECS[m.type].label;
  }
}

/** Every one of `tracks` by id, numbered when a name is there twice. */
export function trackNames(p: Patch, tracks: ModuleState[]): Map<string, string> {
  const names = tracks.map((m) => nameOf(p, m));
  const seen = new Map<string, number>();
  return new Map(
    tracks.map((m, i) => {
      const n = (seen.get(names[i]) ?? 0) + 1;
      seen.set(names[i], n);
      return [m.id, names.filter((x) => x === names[i]).length > 1 ? `${names[i]} ${n}` : names[i]];
    }),
  );
}

const ORDER: Partial<Record<ModuleType, number>> = { drums: 0, drumseq: 0, euclid: 1, bass: 2, acidseq: 2, lead: 3, multiseq: 3, chordarp: 4, pad: 4 };
/** Rack by rack, and in each the drums first, then bass, lead and chords. */
export function inOrder(p: Patch, tracks: ModuleState[]): ModuleState[] {
  const racks = (p.racks ?? []).map((r) => r.id);
  const key = (m: ModuleState) => (m.rack ? 1 + racks.indexOf(m.rack) : 0) * 10 + (ORDER[m.type] ?? 5);
  return [...tracks].sort((a, b) => key(a) - key(b));
}
