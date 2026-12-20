// Song (arrangement) mutations. Mute is audio-only; patterns are never touched.
import { lanesOf, lanesToSong, type Lanes } from '../core/arrangement';
import { isVariantModule } from '../engine-client/scenes';
import { autoArrange, createSongPart, songTracks } from '../core/song';
import type { Clip, ModuleState, Patch, Song, SongPart } from '../core/types';
import { makeVariant, type VariationAmount } from './actions';
import { getSettings } from './settings';
import { store } from './store';

/** Section edits invalidate the lanes (they are re-derived from the sections); toggling `enabled` keeps them. */
const setSong = (fn: (song: Song, p: Patch) => Song) =>
  store.updatePatch((p) => {
    let next = fn(p.song, p);
    if (next.parts !== p.song.parts && next.auto) { // a hand edit: the arrangement is the user's now
      const { auto: _auto, ...mine } = next;
      next = mine;
    }
    if (next.parts === p.song.parts || !next.lanes) return { ...p, song: next };
    const { lanes: _lanes, ...rest } = next;
    return { ...p, song: rest };
  });
const mapPart = (id: string, fn: (part: SongPart) => SongPart) =>
  setSong((s) => ({ ...s, parts: s.parts.map((part) => (part.id === id ? fn(part) : part)) }));

export function setSongEnabled(on: boolean) {
  setSong((s) => ({ ...s, enabled: on }));
}

/** Arrange: set (or with null clear) the loop region, in bars from the song start. One undo step. */
export function setLoop(loop: { start: number; len: number } | null) {
  store.updatePatch((p) => {
    const { loop: _old, ...rest } = p.song;
    return { ...p, song: loop ? { ...rest, loop } : rest };
  });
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

const compileLanes = (p: Patch, lanes: Lanes): Song =>
  lanesToSong(lanes, songTracks(p).map((m) => m.id), p.song, (track, variant) => !!p.modules.find((m) => m.id === track)?.variants?.some((v) => v.id === variant));

/** Arrange: replace all lanes (one undo step) and recompile the sections the engine plays. */
export function commitLanes(lanes: Lanes) {
  store.updatePatch((p) => {
    const { auto: _auto, ...song } = compileLanes(p, lanes); // (a hand edit: the user's arrangement now)
    return { ...p, song };
  });
}

export interface ClipRef {
  track: string;
  start: number;
}

/** Edit the referenced clips (and optionally the patch's modules) as one undo step. */
function editClips(items: ClipRef[], fn: (clip: Clip, track: ModuleState) => { clip: Clip; module?: ModuleState } | null) {
  store.updatePatch((p) => {
    const lanes = lanesOf(p.song, songTracks(p).map((m) => m.id));
    let modules = p.modules;
    for (const { track, start } of items) {
      const mod = modules.find((m) => m.id === track);
      const clips = lanes[track];
      const i = clips?.findIndex((c) => c.start === start) ?? -1;
      if (!mod || i < 0) continue;
      const res = fn(clips[i], mod);
      if (!res) continue;
      clips[i] = res.clip;
      if (res.module) modules = modules.map((m) => (m.id === track ? res.module! : m));
    }
    const next = { ...p, modules };
    return { ...next, song: compileLanes(next, lanes) };
  });
}

/** Give each clip a new variation of its track's module (drums, bass, lead, pad). */
export function addVariationToClips(items: ClipRef[], amount: VariationAmount) {
  const genre = store.get().patch.genre;
  editClips(items, (clip, mod) => {
    if (!isVariantModule(mod)) return null;
    const variant = makeVariant(mod, genre, amount, `Var ${(mod.variants?.length ?? 0) + 1}`);
    return { clip: { ...clip, variant: variant.id }, module: { ...mod, variants: [...(mod.variants ?? []), variant] } };
  });
}

/** Back to the module as it is in the rack (null) or to a stored variant. */
export function setClipsVariant(items: ClipRef[], variant: string | null) {
  editClips(items, (clip) => {
    const { variant: _old, ...rest } = clip;
    return { clip: variant ? { ...rest, variant } : rest };
  });
}

/** Fade these clips' level in from silence over `fadeIn` bars and out to silence over `fadeOut` bars (0 = off); undefined keeps what is there. */
export function setClipsFade(items: ClipRef[], fade: { fadeIn?: number; fadeOut?: number; curve?: 'linear' | 'slow' | 'fast' }) {
  editClips(items, (clip) => {
    const next: Clip = { ...clip };
    if (fade.fadeIn !== undefined) next.fadeIn = Math.min(fade.fadeIn, clip.len);
    if (fade.fadeOut !== undefined) next.fadeOut = fade.fadeOut;
    if (fade.curve) next.fadeCurve = fade.curve;
    return { clip: next };
  });
}

/** Glide the knobs from the previous clip's state into these clips over `bars` bars (0 = off). */
export function setClipsGlide(items: ClipRef[], bars: number) {
  editClips(items, (clip) => {
    const { glide: _old, ...rest } = clip;
    return { clip: bars > 0 ? { ...rest, glide: Math.min(bars, clip.len) } : rest };
  });
}
