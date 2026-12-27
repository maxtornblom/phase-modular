// Song arrangement: ordered parts, each a number of bars with some modules muted.
import { newId } from './patch';
import { normalizeClips, normalizeMarkers } from './arrangement';
import { normalizeAutomation } from './automation';
import { STRIP, channelOf, idFits } from './strips';
import type { AutoLane, Clip, ModuleState, ModuleType, Patch, Song, SongPart } from './types';

export const SONG_TRACK_TYPES: ModuleType[] = ['drums', 'bass', 'lead', 'pad', 'drumseq', 'acidseq', 'euclid', 'chordarp', 'multiseq'];
/** The role a song track plays in an arrangement: a drum sequencer (or a Euclid rhythm) is drums, an acid seq the bass,
 *  a chord arp a lead. The note sequencers are muted by sending nothing (the voices they play ring out). */
export const songRole = (t: ModuleType): ModuleType => (t === 'drumseq' || t === 'euclid' ? 'drums' : t === 'acidseq' ? 'bass' : t === 'chordarp' || t === 'multiseq' ? 'lead' : t);
/** Activity id the engine emits once per bar in song mode; value = song bar (0..total-1). */
export const SONG_ACTIVITY_ID = '__song';

export const defaultSong = (): Song => ({ enabled: false, parts: [] });

export function songTotalBars(song: Pick<Song, 'enabled' | 'parts'>): number {
  return song.parts.reduce((n, p) => n + p.bars, 0);
}

/** Song bar is wrapped modulo the total. Returns null when there are no parts. */
export function partAtBar(song: Pick<Song, 'enabled' | 'parts'>, songBar: number): { index: number; part: SongPart; barInPart: number; startBar: number } | null {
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

function parseVariantMap(raw: unknown, moduleIds: Set<string>): Record<string, string> | undefined {
  if (typeof raw !== 'object' || raw === null) return undefined;
  const out: Record<string, string> = {};
  for (const [id, v] of Object.entries(raw as Record<string, unknown>)) if (moduleIds.has(id) && typeof v === 'string' && v) out[id] = v;
  return Object.keys(out).length ? out : undefined;
}

function parseGlides(raw: unknown, moduleIds: Set<string>): SongPart['glides'] {
  if (typeof raw !== 'object' || raw === null) return undefined;
  const out: NonNullable<SongPart['glides']> = {};
  for (const [id, g] of Object.entries(raw as Record<string, unknown>)) {
    const o = g as { from?: unknown; offset?: unknown; total?: unknown };
    if (!moduleIds.has(id) || typeof o !== 'object' || o === null) continue;
    const offset = Number(o.offset);
    const total = Number(o.total);
    if (Number.isFinite(offset) && Number.isFinite(total) && total >= 1 && offset >= 0) out[id] = { from: typeof o.from === 'string' && o.from ? o.from : null, offset: Math.round(offset), total: Math.round(total) };
  }
  return Object.keys(out).length ? out : undefined;
}

function parseFades(raw: unknown, moduleIds: Set<string>): SongPart['fades'] {
  if (typeof raw !== 'object' || raw === null) return undefined;
  const out: NonNullable<SongPart['fades']> = {};
  for (const [id, g] of Object.entries(raw as Record<string, unknown>)) {
    const o = g as { dir?: unknown; offset?: unknown; total?: unknown; curve?: unknown };
    if (!moduleIds.has(id) || typeof o !== 'object' || o === null) continue;
    const offset = Number(o.offset);
    const total = Number(o.total);
    if ((o.dir === 'in' || o.dir === 'out') && Number.isFinite(offset) && Number.isFinite(total) && total >= 1 && offset >= 0)
      out[id] = { dir: o.dir, offset: Math.round(offset), total: Math.round(total), curve: o.curve === 'slow' || o.curve === 'fast' ? o.curve : 'linear' };
  }
  return Object.keys(out).length ? out : undefined;
}

/** Never throws. Valid input comes back structurally identical (same key order). */
export function normalizeSong(raw: unknown, moduleIds: Set<string>, moduleTypes?: ReadonlyMap<string, ModuleType>): Song {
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
        const part: SongPart = {
          id: typeof o.id === 'string' && o.id ? o.id : newId('part'),
          name: typeof o.name === 'string' ? o.name.slice(0, 24) : `Part ${parts.length + 1}`,
          bars: clampBars(bars),
          muted,
        };
        const variants = parseVariantMap(o.variants, moduleIds);
        if (variants) part.variants = variants;
        const glides = parseGlides(o.glides, moduleIds);
        if (glides) part.glides = glides;
        const fades = parseFades(o.fades, moduleIds);
        if (fades) part.fades = fades;
        parts.push(part);
      }
    }
    const song: Song = { enabled: r.enabled === true, parts };
    if (r.auto === true) song.auto = true;
    if (typeof r.loop === 'object' && r.loop !== null) {
      const start = Math.round(Number((r.loop as Record<string, unknown>).start));
      const len = Math.round(Number((r.loop as Record<string, unknown>).len));
      if (Number.isFinite(start) && Number.isFinite(len) && start >= 0 && len >= 1) song.loop = { start, len };
    }
    if (typeof r.lanes === 'object' && r.lanes !== null) {
      const lanes: Record<string, Clip[]> = {};
      for (const [id, raw] of Object.entries(r.lanes as Record<string, unknown>)) {
        if (!moduleIds.has(id) || !Array.isArray(raw)) continue;
        lanes[id] = normalizeClips(raw.filter((c): c is Clip => typeof c === 'object' && c !== null && Number.isFinite((c as Clip).start) && Number.isFinite((c as Clip).len)));
      }
      song.lanes = lanes;
    }
    const markers = normalizeMarkers(r.markers);
    if (markers) song.markers = markers;
    const automation = moduleTypes ? normalizeAutomation(r.automation, moduleTypes, moduleIds) : undefined;
    if (automation) song.automation = automation;
    return song;
  } catch {
    return defaultSong();
  }
}

export function pruneSong(song: Song, moduleIds: Set<string>): Song {
  const keep = <T,>(rec: Record<string, T> | undefined): Record<string, T> | undefined => {
    if (!rec) return undefined;
    const out = Object.fromEntries(Object.entries(rec).filter(([id]) => moduleIds.has(id)));
    return Object.keys(out).length ? out : undefined;
  };
  const next: Song = {
    ...song,
    parts: song.parts.map((p) => {
      const { variants, glides, fades, ...rest } = p;
      const v = keep(variants);
      const g = keep(glides);
      const f = keep(fades);
      return { ...rest, muted: p.muted.filter((id) => moduleIds.has(id)), ...(v ? { variants: v } : {}), ...(g ? { glides: g } : {}), ...(f ? { fades: f } : {}) };
    }),
  };
  if (song.lanes) next.lanes = Object.fromEntries(Object.entries(song.lanes).filter(([id]) => moduleIds.has(id)));
  if (song.automation) {
    const automation = song.automation.filter((l) => idFits(l.module, (id) => moduleIds.has(id)));
    if (automation.length) next.automation = automation;
    else delete next.automation;
  }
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
  const { lanes: old, ...rest } = song;
  const now = (id: string) => (afterIds.has(id) ? id : map.get(id));
  // (a part that is new plays the same clips, faded and coloured as they were; the variations were the old one's. One that nothing
  // stands for any more takes its clips along, and one without clips plays where the sections let it)
  const lanes: Record<string, Clip[]> = {};
  for (const [id, clips] of Object.entries(old ?? {})) {
    const to = now(id);
    if (to) lanes[to] = to === id ? clips : clips.map(({ variant: _v, glide: _g, ...c }) => c);
  }
  let automation: AutoLane[] | undefined;
  if (song.automation) {
    const seen = new Set<string>();
    const lanes: AutoLane[] = [];
    for (const l of song.automation) {
      // (the lane of a part's mixer channel goes where the part goes)
      const ch = channelOf(l.module);
      const to = ch !== null && map.has(ch) ? STRIP + map.get(ch) : map.get(l.module);
      const module = idFits(l.module, (id) => afterIds.has(id)) ? l.module : to;
      const key = module + '\u0000' + l.param;
      if (!module || seen.has(key)) continue;
      seen.add(key);
      lanes.push(module === l.module ? l : { ...l, module });
    }
    if (lanes.length) automation = lanes;
  }
  const { automation: _automation, ...rest2 } = rest;
  return {
    ...rest2,
    ...(automation ? { automation } : {}),
    ...(old ? { lanes } : {}),
    parts: song.parts.map((p) => {
      const muted: string[] = [];
      for (const id of p.muted) {
        const next = afterIds.has(id) ? id : map.get(id);
        if (next && !muted.includes(next)) muted.push(next);
      }
      const fades = p.fades && Object.fromEntries(Object.entries(p.fades).flatMap(([id, f]) => (now(id) ? [[now(id)!, f]] : [])));
      return { ...p, muted, ...(fades ? { fades } : {}) };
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
  const present = new Set(tracks.map((m) => songRole(m.type)));
  const parts = ARRANGEMENT.map((a) => {
    const plays = new Set<ModuleType>(a.plays);
    if (![...plays].some((t) => present.has(t))) {
      const fb = (['pad', 'drums', 'bass', 'lead'] as ModuleType[]).find((t) => present.has(t));
      if (fb) plays.add(fb);
    }
    const muted = tracks.filter((m) => !plays.has(songRole(m.type))).map((m) => m.id);
    return createSongPart(a.name, unitBars * a.mult, muted);
  });
  return { enabled: true, parts };
}
