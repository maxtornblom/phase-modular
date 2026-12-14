// Song (arrangement) mutations. Mute is audio-only; patterns are never touched.
import { lanesToSong, type Lanes } from '../core/arrangement';
import { autoArrange, createSongPart, songTracks } from '../core/song';
import type { Patch, Song, SongPart } from '../core/types';
import { getSettings } from './settings';
import { store } from './store';

/** Section edits invalidate the lanes (they are re-derived from the sections); toggling `enabled` keeps them. */
const setSong = (fn: (song: Song, p: Patch) => Song) =>
  store.updatePatch((p) => {
    const next = fn(p.song, p);
    if (next.parts === p.song.parts || !next.lanes) return { ...p, song: next };
    const { lanes: _lanes, ...rest } = next;
    return { ...p, song: rest };
  });
const mapPart = (id: string, fn: (part: SongPart) => SongPart) =>
  setSong((s) => ({ ...s, parts: s.parts.map((part) => (part.id === id ? fn(part) : part)) }));

export function setSongEnabled(on: boolean) {
  setSong((s) => ({ ...s, enabled: on }));
}

export function addSongPart(afterIndex?: number) {
  setSong((s) => {
    const part = createSongPart(`Part ${s.parts.length + 1}`, getSettings().partBars);
    const at = afterIndex === undefined ? s.parts.length : Math.min(s.parts.length, Math.max(0, afterIndex + 1));
    const parts = [...s.parts];
    parts.splice(at, 0, part);
    return { ...s, parts };
  });
}

export function removeSongPart(id: string) {
  setSong((s) => ({ ...s, parts: s.parts.filter((part) => part.id !== id) }));
}

export function renameSongPart(id: string, name: string) {
  mapPart(id, (part) => ({ ...part, name: name.trim().slice(0, 24) || part.name }));
}

export function moveSongPart(id: string, delta: number) {
  setSong((s) => {
    const i = s.parts.findIndex((part) => part.id === id);
    const j = i + delta;
    if (i < 0 || j < 0 || j >= s.parts.length) return s;
    const parts = [...s.parts];
    [parts[i], parts[j]] = [parts[j], parts[i]];
    return { ...s, parts };
  });
}

export function setSongPartBars(id: string, bars: number) {
  const n = Math.min(128, Math.max(1, Math.round(Number(bars)) || 1));
  mapPart(id, (part) => ({ ...part, bars: n }));
}

export function toggleSongMute(partId: string, moduleId: string) {
  mapPart(partId, (part) => ({
    ...part,
    muted: part.muted.includes(moduleId) ? part.muted.filter((m) => m !== moduleId) : [...part.muted, moduleId],
  }));
}

export function autoArrangeSong() {
  store.updatePatch((p) => ({ ...p, song: autoArrange(p, getSettings().partBars) }));
}

export function clearSong() {
  setSong((s) => ({ ...s, parts: [] }));
}

/** Arrange: replace all lanes (one undo step) and recompile the sections the engine plays. */
export function commitLanes(lanes: Lanes) {
  store.updatePatch((p) => ({ ...p, song: lanesToSong(lanes, songTracks(p).map((m) => m.id), p.song) }));
}
