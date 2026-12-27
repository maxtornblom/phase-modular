// Arrange lanes: per-track clips that compile to the sections (song parts) the engine plays.
// A clip is a run of bars in which one track plays. Sections are cut at every clip edge.
import { newId } from './patch';
import { cutLaneToLoop, spliceLane } from './automation';
import type { AutoLane, Clip, Song, SongMarker, SongPart } from './types';

export type Lanes = Record<string, Clip[]>;

const MAX_SECTION_BARS = 128;
export const clipEnd = (c: Clip): number => c.start + c.len;

/** "#rrggbb", the only way a colour is written in a song. */
export const isColor = (v: unknown): v is string => typeof v === 'string' && /^#[0-9a-f]{6}$/i.test(v);

/** Sort, drop empty clips, and let the later clip win where two overlap. */
export function normalizeClips(clips: Clip[]): Clip[] {
  const out: Clip[] = [];
  for (const c of [...clips].sort((a, b) => a.start - b.start || a.len - b.len)) {
    const start = Math.max(0, Math.round(c.start));
    const len = Math.round(c.len);
    if (len < 1) continue;
    const prev = out[out.length - 1];
    if (prev && clipEnd(prev) > start) {
      prev.len = start - prev.start;
      if (prev.len < 1) out.pop();
    }
    out.push({ ...c, start, len });
  }
  for (const c of out) {
    const g = Math.min(Math.round(c.glide ?? 0), c.len);
    if (g >= 1) c.glide = g;
    else delete c.glide;
    if (!c.variant) delete c.variant;
    const fi = Math.max(0, Math.round(c.fadeIn ?? 0));
    const fo = Math.max(0, Math.min(Math.round(c.fadeOut ?? 0), c.len - fi));
    if (fi >= 1) c.fadeIn = Math.min(fi, c.len);
    else delete c.fadeIn;
    if (fo >= 1) c.fadeOut = fo;
    else delete c.fadeOut;
    if (!c.fadeIn && !c.fadeOut) delete c.fadeCurve;
    if (!isColor(c.color)) delete c.color;
  }
  return out;
}

/** Insert a clip; whatever lies under it is trimmed, split or removed. */
export function placeClip(clips: Clip[], clip: Clip): Clip[] {
  const end = clipEnd(clip);
  const rest: Clip[] = [];
  for (const c of clips) {
    if (clipEnd(c) <= clip.start || c.start >= end) rest.push(c);
    else {
      if (c.start < clip.start) rest.push({ ...c, len: clip.start - c.start });
      if (clipEnd(c) > end) rest.push({ ...c, start: end, len: clipEnd(c) - end, glide: undefined });
    }
  }
  return normalizeClips([...rest, clip]);
}

export const clipAt = (clips: Clip[], bar: number): Clip | undefined => clips.find((c) => bar >= c.start && bar < clipEnd(c));

/** Cut the clip under `bar` in two (no-op on a clip edge). */
export function splitAt(clips: Clip[], bar: number): Clip[] {
  const c = clipAt(clips, bar);
  if (!c || bar <= c.start) return clips;
  return normalizeClips([...clips.filter((x) => x !== c), { ...c, len: bar - c.start, fadeOut: undefined }, { ...c, start: bar, len: clipEnd(c) - bar, glide: undefined, fadeIn: undefined }]);
}

/** Lanes of an old-style song: consecutive sections in which a track is not muted, and plays the same variant, become one clip. */
export function songToLanes(song: Song, trackIds: string[]): Lanes {
  const lanes: Lanes = {};
  for (const id of trackIds) lanes[id] = [];
  let at = 0;
  for (const part of song.parts) {
    for (const id of trackIds) {
      if (part.muted.includes(id)) continue;
      const lane = lanes[id];
      const last = lane[lane.length - 1];
      const variant = part.variants?.[id];
      if (last && clipEnd(last) === at && last.variant === variant) last.len += part.bars;
      else lane.push({ start: at, len: part.bars, ...(variant ? { variant } : {}) });
    }
    at += part.bars;
  }
  return lanes;
}

/** The lanes to show: stored ones (pruned to existing tracks) or derived from the sections. */
export function lanesOf(song: Song, trackIds: string[]): Lanes {
  if (!song.lanes) return songToLanes(song, trackIds);
  const lanes: Lanes = {};
  // (a track that came after the lanes were drawn has none yet: it plays where the sections let it)
  const late = trackIds.filter((id) => !song.lanes![id]);
  const played = late.length ? songToLanes(song, late) : {};
  for (const id of trackIds) lanes[id] = normalizeClips(song.lanes[id] ?? played[id]);
  return lanes;
}

export function lanesTotalBars(lanes: Lanes): number {
  let end = 0;
  for (const clips of Object.values(lanes)) for (const c of clips) end = Math.max(end, clipEnd(c));
  return end;
}

/** Compile lanes into sections. Section names come from the markers; without any, they survive where an old section started at the same bar. */
export function lanesToSong(lanes: Lanes, trackIds: string[], prev: Song, validVariant: (track: string, variant: string) => boolean = () => true): Song {
  const total = lanesTotalBars(lanes);
  const cuts = new Set<number>([0, total]);
  for (const id of trackIds)
    for (const c of lanes[id] ?? []) {
      cuts.add(c.start);
      cuts.add(clipEnd(c));
      if (c.glide) cuts.add(c.start + c.glide);
      if (c.fadeIn) cuts.add(c.start + c.fadeIn);
      if (c.fadeOut) cuts.add(clipEnd(c) - c.fadeOut);
    }
  const sorted = [...cuts].filter((b) => b <= total).sort((a, b) => a - b);

  const prevStarts = new Map<number, SongPart>();
  let at = 0;
  for (const part of prev.parts) (prevStarts.set(at, part), (at += part.bars));

  const parts: SongPart[] = [];
  for (let i = 0; i + 1 < sorted.length; i++) {
    const from = sorted[i];
    const to = sorted[i + 1];
    const muted = trackIds.filter((id) => !(lanes[id] ?? []).some((c) => c.start <= from && clipEnd(c) >= to));
    const variants: NonNullable<SongPart['variants']> = {};
    const glides: NonNullable<SongPart['glides']> = {};
    const fades: NonNullable<SongPart['fades']> = {};
    for (const id of trackIds) {
      const clips = lanes[id] ?? [];
      const c = clips.find((x) => x.start <= from && clipEnd(x) >= to);
      if (!c) continue;
      const to_ = c.variant && validVariant(id, c.variant) ? c.variant : null;
      if (to_) variants[id] = to_;
      if (c.glide && from >= c.start && to <= c.start + c.glide) {
        const before = clips.find((x) => clipEnd(x) === c.start);
        const from_ = before?.variant && validVariant(id, before.variant) ? before.variant : null;
        if (from_ !== to_) glides[id] = { from: from_, offset: from - c.start, total: c.glide };
      }
      const curve = c.fadeCurve ?? 'linear';
      if (c.fadeIn && from >= c.start && to <= c.start + c.fadeIn) fades[id] = { dir: 'in', offset: from - c.start, total: c.fadeIn, curve };
      else if (c.fadeOut && from >= clipEnd(c) - c.fadeOut) fades[id] = { dir: 'out', offset: from - (clipEnd(c) - c.fadeOut), total: c.fadeOut, curve };
    }
    const old = prevStarts.get(from);
    for (let s = from; s < to; s += MAX_SECTION_BARS) {
      const bars = Math.min(MAX_SECTION_BARS, to - s);
      const part: SongPart = { id: old && s === from ? old.id : newId('part'), name: markerAt(prev.markers, s)?.name ?? (old && s === from ? old.name : `Part ${parts.length + 1}`), bars, muted: [...muted] };
      if (Object.keys(variants).length) part.variants = { ...variants };
      if (Object.keys(glides).length) part.glides = JSON.parse(JSON.stringify(glides));
      if (Object.keys(fades).length) part.fades = JSON.parse(JSON.stringify(fades));
      if (s !== from && part.glides) for (const g of Object.values(part.glides)) g.offset += s - from;
      if (s !== from && part.fades) for (const g of Object.values(part.fades)) g.offset += s - from;
      parts.push(part);
    }
  }
  return { enabled: prev.enabled, parts, ...(prev.markers ? { markers: prev.markers } : {}), ...(prev.loop ? { loop: prev.loop } : {}), ...(prev.automation ? { automation: prev.automation } : {}), lanes: Object.fromEntries(trackIds.map((id) => [id, normalizeClips(lanes[id] ?? [])])) };
}

/**
 * The song as the engine plays it: with a loop region only that stretch, cut out of the sections
 * (a section cut on the left starts partway into its glides). Without a loop, or when the loop lies
 * outside the song, the song is unchanged.
 */
export function loopSong(song: Song): Song {
  const loop = song.loop;
  if (!loop) return song;
  const end = loop.start + loop.len;
  const parts: SongPart[] = [];
  let at = 0;
  for (const part of song.parts) {
    const a = Math.max(at, loop.start);
    const b = Math.min(at + part.bars, end);
    if (b > a) {
      const next: SongPart = { ...part, bars: b - a };
      if (part.glides && a > at) next.glides = Object.fromEntries(Object.entries(part.glides).map(([id, g]) => [id, { ...g, offset: g.offset + (a - at) }]));
      if (part.fades && a > at) next.fades = Object.fromEntries(Object.entries(part.fades).map(([id, g]) => [id, { ...g, offset: g.offset + (a - at) }]));
      parts.push(next);
    }
    at += part.bars;
  }
  if (!parts.length) return song;
  const out: Song = { ...song, parts };
  if (song.automation) out.automation = song.automation.map((l) => cutLaneToLoop(l, loop.start, parts.reduce((n, x) => n + x.bars, 0)));
  return out;
}

// ---- named sections ----

export const MAX_SONG_BARS = 2048;
/** How long an empty section after the end of the song is drawn (it counts once there are clips in it). */
const GHOST_BARS = 8;

/** Sort, first one at bar 0, one per bar, names and colours checked; undefined when nothing is left. */
export function normalizeMarkers(raw: unknown): SongMarker[] | undefined {
  if (!Array.isArray(raw)) return undefined;
  const byStart = new Map<number, SongMarker>();
  const ids = new Set<string>();
  for (const rm of raw as unknown[]) {
    if (typeof rm !== 'object' || rm === null) continue;
    const o = rm as Record<string, unknown>;
    const start = Math.round(Number(o.start));
    if (!Number.isFinite(start) || start < 0 || start > MAX_SONG_BARS) continue;
    let id = typeof o.id === 'string' && o.id ? o.id : newId('sec');
    if (ids.has(id)) id = newId('sec');
    ids.add(id);
    const color = isColor(o.color) ? o.color : undefined;
    byStart.set(start, { id, name: (typeof o.name === 'string' && o.name.trim().slice(0, 24)) || 'Section', start, ...(color ? { color } : {}) });
  }
  const out = [...byStart.values()].sort((a, b) => a.start - b.start);
  if (!out.length) return undefined;
  if (out[0].start > 0) out[0] = { ...out[0], start: 0 };
  return out;
}

/** The sections of a song without markers of its own: its parts, where those that only split a section (a fill, its second half, a clip edge) belong to the one before. */
export function markersFromParts(song: Song): SongMarker[] {
  const out: SongMarker[] = [];
  let at = 0;
  for (const part of song.parts) {
    const last = out[out.length - 1]?.name;
    const goesOn = last !== undefined && (part.name === 'Fill' || part.name === last || part.name === `${last} +` || (!!song.lanes && /^Part \d+$/.test(part.name)));
    if (!goesOn) out.push({ id: part.id, name: part.name || `Section ${out.length + 1}`, start: at });
    at += part.bars;
  }
  return out;
}

export const markersOf = (song: Song): SongMarker[] => (song.markers?.length ? song.markers : markersFromParts(song));

/** The marker whose section bar `bar` lies in. */
export const markerAt = (markers: SongMarker[] | undefined, bar: number): SongMarker | undefined => markers?.filter((m) => m.start <= bar).pop();

/** Sections with their length: up to the next one or the end of the song; those after the end are empty. */
export function sectionsOf(markers: SongMarker[], total: number): (SongMarker & { len: number; empty: boolean })[] {
  return markers.map((m, i) => {
    const next = markers[i + 1]?.start;
    const empty = m.start >= total;
    return { ...m, len: next !== undefined ? next - m.start : empty ? GHOST_BARS : total - m.start, empty };
  });
}

/** Everything that lies on the song's bars and has to move together. */
export interface Timeline {
  lanes: Lanes;
  markers: SongMarker[];
  automation?: AutoLane[];
  loop?: { start: number; len: number };
}

const mapLanes = (lanes: Lanes, fn: (clips: Clip[]) => Clip[]): Lanes => Object.fromEntries(Object.entries(lanes).map(([id, clips]) => [id, normalizeClips(fn(clips))]));
/** What is left of a clip whose start was cut off: it no longer glides or fades in. */
const headless = (c: Clip): Clip => {
  const { glide: _g, fadeIn: _f, ...rest } = c;
  return rest;
};
const tailless = (c: Clip): Clip => {
  const { fadeOut: _f, ...rest } = c;
  return rest;
};

/** Open `n` empty bars at bar `at`. A clip over that bar is cut in two; with `stretch` it plays on through, as do clips that end there. */
export function insertBars(t: Timeline, at: number, n: number, stretch = false): Timeline {
  const lanes = mapLanes(t.lanes, (clips) =>
    clips.flatMap((c) => {
      if (c.start >= at) return [{ ...c, start: c.start + n }];
      if (stretch && clipEnd(c) >= at) return [{ ...c, len: c.len + n }];
      if (clipEnd(c) <= at) return [c];
      return [tailless({ ...c, len: at - c.start }), headless({ ...c, start: at + n, len: clipEnd(c) - at })];
    }),
  );
  const loop = t.loop && (t.loop.start >= at ? { ...t.loop, start: t.loop.start + n } : t.loop.start + t.loop.len > at || (stretch && t.loop.start + t.loop.len === at) ? { ...t.loop, len: t.loop.len + n } : t.loop);
  return {
    lanes,
    markers: t.markers.map((m) => (m.start >= at ? { ...m, start: m.start + n } : m)),
    ...(t.automation ? { automation: t.automation.map((l) => spliceLane(l, [{ from: 0, to: at }, { from: at, gap: n }, { from: at }])) } : {}),
    ...(loop ? { loop } : {}),
  };
}

/** Take the bars [from, to) out: what follows moves up, a clip that played through goes on without a gap. */
export function removeBars(t: Timeline, from: number, to: number): Timeline {
  const n = to - from;
  if (n <= 0) return t;
  const lanes = mapLanes(t.lanes, (clips) =>
    clips.flatMap((c) => {
      const end = clipEnd(c);
      if (end <= from) return [c];
      if (c.start >= to) return [{ ...c, start: c.start - n }];
      if (c.start < from) return [{ ...c, len: c.len - (Math.min(end, to) - from) }];
      return end > to ? [headless({ ...c, start: from, len: end - to })] : [];
    }),
  );
  const markers: SongMarker[] = [];
  for (const m of t.markers) {
    if (m.start < from) markers.push(m);
    else if (m.start >= to) markers.push({ ...m, start: m.start - n });
  }
  // a section that began inside and goes on after the cut begins there now
  const cut = t.markers.filter((m) => m.start >= from && m.start < to).pop();
  const total = lanesTotalBars(t.lanes);
  if (cut && to < total && !t.markers.some((m) => m.start === to)) markers.push({ ...cut, start: from });
  markers.sort((a, b) => a.start - b.start);
  if (markers.length && markers[0].start > 0) markers[0] = { ...markers[0], start: 0 };
  let loop = t.loop;
  if (loop) {
    const shift = (b: number) => (b <= from ? b : b >= to ? b - n : from);
    const a = shift(loop.start);
    const b = shift(loop.start + loop.len);
    loop = b > a ? { start: a, len: b - a } : undefined;
  }
  return {
    lanes,
    markers,
    ...(t.automation ? { automation: t.automation.map((l) => spliceLane(l, [{ from: 0, to: from }, { from: to }])) } : {}),
    ...(loop ? { loop } : {}),
  };
}

/** Repeat the bars [from, to) right after themselves. A clip that plays through them just gets longer. The new bars have no marker yet. */
export function copyBars(t: Timeline, from: number, to: number): Timeline {
  const n = to - from;
  if (n <= 0) return t;
  const lanes = mapLanes(t.lanes, (clips) =>
    clips.flatMap((c) => {
      const end = clipEnd(c);
      if (end <= from) return [c];
      if (c.start >= to) return [{ ...c, start: c.start + n }];
      if (c.start <= from && end >= to && (c.start < from || end > to)) return [{ ...c, len: c.len + n }];
      if (c.start < from) return [c, headless({ ...c, start: to, len: end - from })]; // ends inside: its end comes again
      if (end > to) return [tailless({ ...c, len: to - c.start }), { ...c, start: c.start + n }]; // begins inside and goes on after the copy
      return [c, { ...c, start: c.start + n }];
    }),
  );
  const opened = insertBars(t, to, n);
  return { ...opened, lanes, ...(t.automation ? { automation: t.automation.map((l) => spliceLane(l, [{ from: 0, to }, { from, to }, { from: to }])) } : {}) };
}

/** "Drop" -> "Drop 2" -> "Drop 3": the first number not taken. */
export function nextName(name: string, taken: string[]): string {
  const stem = name.replace(/ \d+$/, '').slice(0, 20);
  let i = 2;
  while (taken.includes(`${stem} ${i}`)) i++;
  return `${stem} ${i}`;
}
