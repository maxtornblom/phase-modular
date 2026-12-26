// Which modules make no sound, so the app shows no activity on them. The engine still reports their steps: the mixer only
// turns a silenced part down to level 0, and a part a section rests only has its gate closed.
import type { Patch } from '../core/types';
import { loopSong } from '../core/arrangement';
import { silentModules } from '../core/audible';
import { desks, voiceOfPart } from '../core/parts';
import { silencedBy } from './protocol';

export interface Quiet {
  /** silenced by the mixer: off, solo, a rack that is off */
  always: string[];
  /** the sections as the engine plays them (the loop region only), each with what rests in it; empty while the song is off */
  parts: { bars: number; ids: string[] }[];
}

export function quietModules(p: Patch): Quiet {
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const owners = [...desks(p).values()];
  // the modules of a part behind its mixer rest with it, once everything that plays into that mixer does
  const withVoices = (tracks: Iterable<string>): string[] => {
    const out = new Set(tracks);
    for (const onDesk of owners)
      if (onDesk.every((id) => out.has(id))) for (const id of onDesk) for (const own of voiceOfPart(p, byId.get(id)!)) out.add(own);
    return [...out];
  };
  const silenced = silencedBy(p);
  return {
    always: [...new Set([...withVoices(p.modules.filter(silenced).map((m) => m.id)), ...silentModules(p)])],
    parts: p.song.enabled ? loopSong(p.song).parts.map((x) => ({ bars: x.bars, ids: withVoices(x.muted) })) : [],
  };
}
