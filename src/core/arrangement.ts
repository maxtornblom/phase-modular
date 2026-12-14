// Arrange lanes: per-track clips that compile to the sections (song parts) the engine plays.
// A clip is a run of bars in which one track plays. Sections are cut at every clip edge.
import { newId } from './patch';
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
    out.push({ start, len });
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
      if (c.start < clip.start) rest.push({ start: c.start, len: clip.start - c.start });
      if (clipEnd(c) > end) rest.push({ start: end, len: clipEnd(c) - end });
    }
  }
  return normalizeClips([...rest, clip]);
}

export const clipAt = (clips: Clip[], bar: number): Clip | undefined => clips.find((c) => bar >= c.start && bar < clipEnd(c));

/** Cut the clip under `bar` in two (no-op on a clip edge). */
export function splitAt(clips: Clip[], bar: number): Clip[] {
  const c = clipAt(clips, bar);
  if (!c || bar <= c.start) return clips;
  return normalizeClips([...clips.filter((x) => x !== c), { start: c.start, len: bar - c.start }, { start: bar, len: clipEnd(c) - bar }]);
}

/** Lanes of an old-style song: consecutive sections in which a track is not muted become one clip. */
export function songToLanes(song: Song, trackIds: string[]): Lanes {
  const lanes: Lanes = {};
  for (const id of trackIds) lanes[id] = [];
  let at = 0;
  for (const part of song.parts) {
    for (const id of trackIds) {
      if (part.muted.includes(id)) continue;
      const lane = lanes[id];
      const last = lane[lane.length - 1];
      if (last && clipEnd(last) === at) last.len += part.bars;
      else lane.push({ start: at, len: part.bars });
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
export function lanesToSong(lanes: Lanes, trackIds: string[], prev: Song): Song {
  const total = lanesTotalBars(lanes);
  const cuts = new Set<number>([0, total]);
  for (const id of trackIds) for (const c of lanes[id] ?? []) (cuts.add(c.start), cuts.add(clipEnd(c)));
  const sorted = [...cuts].filter((b) => b <= total).sort((a, b) => a - b);

  const prevStarts = new Map<number, SongPart>();
  let at = 0;
  for (const part of prev.parts) (prevStarts.set(at, part), (at += part.bars));

  const parts: SongPart[] = [];
  for (let i = 0; i + 1 < sorted.length; i++) {
    const from = sorted[i];
    const to = sorted[i + 1];
    const muted = trackIds.filter((id) => !(lanes[id] ?? []).some((c) => c.start <= from && clipEnd(c) >= to));
    const old = prevStarts.get(from);
    for (let s = from; s < to; s += MAX_SECTION_BARS) {
      const bars = Math.min(MAX_SECTION_BARS, to - s);
      parts.push({ id: old && s === from ? old.id : newId('part'), name: old && s === from ? old.name : `Part ${parts.length + 1}`, bars, muted: [...muted] });
    }
  }
  return { enabled: prev.enabled, parts, lanes: Object.fromEntries(trackIds.map((id) => [id, normalizeClips(lanes[id] ?? [])])) };
}
