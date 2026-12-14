// Song arrangement: ordered parts, each a number of bars with some modules muted.
import { newId } from './patch';
import { normalizeClips } from './arrangement';
import type { Clip, ModuleState, ModuleType, Patch, Song, SongPart } from './types';

export const SONG_TRACK_TYPES: ModuleType[] = ['drums', 'bass', 'lead', 'pad'];
/** Activity id the engine emits once per bar in song mode; value = song bar (0..total-1). */
export const SONG_ACTIVITY_ID = '__song';

export const defaultSong = (): Song => ({ enabled: false, parts: [] });

export function songTotalBars(song: Song): number {
  return song.parts.reduce((n, p) => n + p.bars, 0);
}

/** Song bar is wrapped modulo the total. Returns null when there are no parts. */
export function partAtBar(song: Song, songBar: number): { index: number; part: SongPart; barInPart: number; startBar: number } | null {
  const total = songTotalBars(song);
  if (total <= 0) return null;
  const bar = ((Math.floor(songBar) % total) + total) % total;
  let start = 0;
  for (let i = 0; i < song.parts.length; i++) {
    const part = song.parts[i];
    if (bar < start + part.bars) return { index: i, part, barInPart: bar - start, startBar: start };
    start += part.bars;
  }
  return null;
}

const clampBars = (n: unknown, def = 8): number => {
  const v = Number(n);
  return Number.isFinite(v) ? Math.min(128, Math.max(1, Math.round(v))) : def;
};

export function createSongPart(name: string, bars: number, muted: string[] = []): SongPart {
  return { id: newId('part'), name: String(name).trim().slice(0, 24), bars: clampBars(bars), muted: [...muted] };
}

export function songTracks(p: Patch): ModuleState[] {
  return p.modules.filter((m) => SONG_TRACK_TYPES.includes(m.type));
}

/** Never throws. Valid input comes back structurally identical (same key order). */
export function normalizeSong(raw: unknown, moduleIds: Set<string>): Song {
  try {
    if (typeof raw !== 'object' || raw === null) return defaultSong();
    const r = raw as Record<string, unknown>;
    const parts: SongPart[] = [];
    if (Array.isArray(r.parts)) {
      for (const rp of r.parts as unknown[]) {
        if (typeof rp !== 'object' || rp === null) continue;
        const o = rp as Record<string, unknown>;
        const bars = Number(o.bars);
        if (!Number.isFinite(bars)) continue;
        const muted: string[] = [];
        if (Array.isArray(o.muted)) {
          for (const id of o.muted as unknown[]) if (typeof id === 'string' && moduleIds.has(id) && !muted.includes(id)) muted.push(id);
        }
        parts.push({
          id: typeof o.id === 'string' && o.id ? o.id : newId('part'),
          name: typeof o.name === 'string' ? o.name.slice(0, 24) : `Part ${parts.length + 1}`,
          bars: clampBars(bars),
          muted,
        });
      }
    }
    const song: Song = { enabled: r.enabled === true, parts };
    if (typeof r.lanes === 'object' && r.lanes !== null) {
      const lanes: Record<string, Clip[]> = {};
      for (const [id, raw] of Object.entries(r.lanes as Record<string, unknown>)) {
        if (!moduleIds.has(id) || !Array.isArray(raw)) continue;
        lanes[id] = normalizeClips(raw.filter((c): c is Clip => typeof c === 'object' && c !== null && Number.isFinite((c as Clip).start) && Number.isFinite((c as Clip).len)));
      }
      song.lanes = lanes;
    }
    return song;
  } catch {
    return defaultSong();
  }
}

export function pruneSong(song: Song, moduleIds: Set<string>): Song {
  const next: Song = { ...song, parts: song.parts.map((p) => ({ ...p, muted: p.muted.filter((id) => moduleIds.has(id)) })) };
  if (song.lanes) next.lanes = Object.fromEntries(Object.entries(song.lanes).filter(([id]) => moduleIds.has(id)));
  return next;
}

/** After a randomize: muted ids that vanished map to a new module of the same type, else are dropped. */
export function remapSongIds(song: Song, before: ModuleState[], after: ModuleState[]): Song {
  const beforeIds = new Set(before.map((m) => m.id));
  const afterIds = new Set(after.map((m) => m.id));
  const fresh = after.filter((m) => !beforeIds.has(m.id));
  const used = new Set<string>();
  const map = new Map<string, string>();
  for (const m of before) {
    if (afterIds.has(m.id)) continue;
    const sub = fresh.find((f) => f.type === m.type && !used.has(f.id));
    if (sub) {
      used.add(sub.id);
      map.set(m.id, sub.id);
    }
  }
  const { lanes: _lanes, ...rest } = song; // lanes are re-derived from the remapped sections
  return {
    ...rest,
    parts: song.parts.map((p) => {
      const muted: string[] = [];
      for (const id of p.muted) {
        const next = afterIds.has(id) ? id : map.get(id);
        if (next && !muted.includes(next)) muted.push(next);
      }
      return { ...p, muted };
    }),
  };
}

const ARRANGEMENT: { name: string; mult: number; plays: ModuleType[] }[] = [
  { name: 'Intro', mult: 1, plays: ['drums', 'pad'] },
  { name: 'Build', mult: 1, plays: ['drums', 'bass', 'pad'] },
  { name: 'Drop', mult: 2, plays: ['drums', 'bass', 'lead', 'pad'] },
  { name: 'Breakdown', mult: 1, plays: ['pad', 'lead'] },
  { name: 'Drop 2', mult: 2, plays: ['drums', 'bass', 'lead', 'pad'] },
  { name: 'Outro', mult: 1, plays: ['drums', 'pad'] },
];

export function autoArrange(p: Patch, unitBars: number): Song {
  const tracks = songTracks(p);
  if (!tracks.length) return { enabled: true, parts: [] };
  const present = new Set(tracks.map((m) => m.type));
  const parts = ARRANGEMENT.map((a) => {
    const plays = new Set<ModuleType>(a.plays);
    if (![...plays].some((t) => present.has(t))) {
      const fb = (['pad', 'drums', 'bass', 'lead'] as ModuleType[]).find((t) => present.has(t));
      if (fb) plays.add(fb);
    }
    const muted = tracks.filter((m) => !plays.has(m.type)).map((m) => m.id);
    return createSongPart(a.name, unitBars * a.mult, muted);
  });
  return { enabled: true, parts };
}
