// Arrange lanes: per-track clips that compile to the sections (song parts) the engine plays.
// A clip is a run of bars in which one track plays. Sections are cut at every clip edge.
import { newId } from './patch';
import { cutLaneToLoop } from './automation';
import type { Clip, Song, SongPart } from './types';

export type Lanes = Record<string, Clip[]>;

const MAX_SECTION_BARS = 128;
export const clipEnd = (c: Clip): number => c.start + c.len;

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
  for (const id of trackIds) lanes[id] = normalizeClips(song.lanes[id] ?? []);
  return lanes;
}

export function lanesTotalBars(lanes: Lanes): number {
  let end = 0;
  for (const clips of Object.values(lanes)) for (const c of clips) end = Math.max(end, clipEnd(c));
  return end;
}

/** Compile lanes into sections. Section names survive where an old section started at the same bar. */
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
      const part: SongPart = { id: old && s === from ? old.id : newId('part'), name: old && s === from ? old.name : `Part ${parts.length + 1}`, bars, muted: [...muted] };
      if (Object.keys(variants).length) part.variants = { ...variants };
      if (Object.keys(glides).length) part.glides = JSON.parse(JSON.stringify(glides));
      if (Object.keys(fades).length) part.fades = JSON.parse(JSON.stringify(fades));
      if (s !== from && part.glides) for (const g of Object.values(part.glides)) g.offset += s - from;
      if (s !== from && part.fades) for (const g of Object.values(part.fades)) g.offset += s - from;
      parts.push(part);
    }
  }
  return { enabled: prev.enabled, parts, ...(prev.loop ? { loop: prev.loop } : {}), ...(prev.automation ? { automation: prev.automation } : {}), lanes: Object.fromEntries(trackIds.map((id) => [id, normalizeClips(lanes[id] ?? [])])) };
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
