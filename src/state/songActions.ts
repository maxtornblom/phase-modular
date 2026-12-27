// Song (arrangement) mutations. Mute is audio-only; patterns are never touched.
import { copyBars, insertBars, lanesOf, lanesToSong, lanesTotalBars, markersOf, MAX_SONG_BARS, nextName, normalizeMarkers, removeBars, sectionsOf, type Lanes, type Timeline } from '../core/arrangement';
import { isVariantModule } from '../engine-client/scenes';
import { autoKnob, cleanPoints, drawPoints, moveClipPoints, type ClipShift } from '../core/automation';
import { FX, MASTER, channelOf, channelState, fxState, idFits } from '../core/strips';
import { newId } from '../core/patch';
import { voiceOfPart } from '../core/parts';
import { autoArrange, createSongPart, songTotalBars } from '../core/song';
import { arrangeTracks, inOrder, usualOrder } from '../core/trackOrder';
import type { AutoLane, AutoPoint, Clip, ModuleState, Patch, Song, SongMarker, SongPart } from '../core/types';
import { makeVariant, type VariationAmount } from './actions';
import { getSettings } from './settings';
import { store } from './store';

/** Edits of the parts invalidate the lanes and the named sections (both are re-derived from the parts); toggling `enabled` keeps them. */
const setSong = (fn: (song: Song, p: Patch) => Song) =>
  store.updatePatch((p) => {
    let next = fn(p.song, p);
    if (next.parts !== p.song.parts && next.auto) { // a hand edit: the arrangement is the user's now
      const { auto: _auto, ...mine } = next;
      next = mine;
    }
    if (next.parts === p.song.parts || (!next.lanes && !next.markers)) return { ...p, song: next };
    const { lanes: _lanes, markers: _markers, ...rest } = next;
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
  store.updatePatch((p) => ({ ...p, song: { ...autoArrange(p, getSettings().partBars), ...(p.song.automation ? { automation: p.song.automation } : {}) } }));
}

export function clearSong() {
  setSong((s) => ({ ...s, parts: [] }));
}

/** The song from its lanes. The named sections are stored from here on, so a clip edit no longer cuts or renames them. */
const compileLanes = (p: Patch, lanes: Lanes, prev: Song = p.song): Song => {
  const markers = markersOf(prev);
  return lanesToSong(lanes, arrangeTracks(p).map((m) => m.id), markers.length ? { ...prev, markers } : prev, (track, variant) => !!p.modules.find((m) => m.id === track)?.variants?.some((v) => v.id === variant));
};

/** A clip that was moved or copied along its track. */
export interface ClipMove extends ClipShift {
  track: string;
}

/** The automation after clips moved: a part's lanes (its module or its voice) go with them. A module of several parts only when all of them move alike. */
function movedAutomation(p: Patch, lanes: AutoLane[], moves: ClipMove[]): AutoLane[] {
  const tracks = arrangeTracks(p).map((track) => {
    const mine = moves.filter((m) => m.track === track.id).sort((a, b) => a.start - b.start);
    const key = JSON.stringify(mine.map((m) => [m.start, m.len, m.to, !!m.copy]));
    return { id: track.id, voice: voiceOfPart(p, track), mine, key };
  });
  return lanes.map((lane) => {
    const of = channelOf(lane.module) ?? lane.module; // (a mixer channel goes with its part)
    const owners = tracks.filter((t) => t.id === of || t.voice.has(of));
    return owners.length && owners.every((t) => t.key === owners[0].key) ? moveClipPoints(lane, owners[0].mine) : lane;
  });
}

/** Arrange: replace all lanes and recompile the sections the engine plays; with `moves` the automation follows the clips. One undo step.
 *  Array.from: a list arriving from QML is an array-like sequence object, not an Array. */
export function commitLanes(lanes: Lanes, moves?: ClipMove[]) {
  store.updatePatch((p) => {
    const { auto: _auto, ...song } = compileLanes(p, lanes); // (a hand edit: the user's arrangement now)
    if (song.automation && moves) song.automation = movedAutomation(p, song.automation, Array.from(moves));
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
    const lanes = lanesOf(p.song, arrangeTracks(p).map((m) => m.id));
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
  const now = store.get().patch;
  editClips(items, (clip, mod) => {
    if (!isVariantModule(mod)) return null;
    const variant = makeVariant(mod, now, amount, `Var ${(mod.variants?.length ?? 0) + 1}`);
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

/** Move a part to place `to` (0 = first) of the list in Arrange; the Mixer follows. One undo step. */
export function moveTrack(id: string, to: number) {
  store.updatePatch((p) => {
    const ids = inOrder(p, arrangeTracks(p)).map((m) => m.id);
    const from = ids.indexOf(id);
    const at = Math.max(0, Math.min(ids.length - 1, Math.round(Number(to)) || 0));
    if (from < 0 || from === at) return p;
    ids.splice(at, 0, ids.splice(from, 1)[0]);
    const { trackOrder: _old, ...rest } = p;
    const usual = usualOrder(p, arrangeTracks(p)).every((m, i) => m.id === ids[i]);
    return usual ? rest : { ...rest, trackOrder: ids };
  });
}

/** Back to the usual order: rack by rack, drums first. */
export function resetTrackOrder() {
  store.updatePatch((p) => {
    if (!p.trackOrder) return p;
    const { trackOrder: _old, ...rest } = p;
    return rest;
  });
}

/** Give these clips a colour like "#ff8f2e", or null for the colour of their track. */
export function setClipsColor(items: ClipRef[], color: string | null) {
  editClips(items, ({ color: _old, ...rest }) => ({ clip: color ? { ...rest, color } : rest }));
}

/** Glide the knobs from the previous clip's state into these clips over `bars` bars (0 = off). */
export function setClipsGlide(items: ClipRef[], bars: number) {
  editClips(items, (clip) => {
    const { glide: _old, ...rest } = clip;
    return { clip: bars > 0 ? { ...rest, glide: Math.min(bars, clip.len) } : rest };
  });
}

// ---- Named sections. Clips, automation, loop and the sections themselves move together; each action is one undo step. ----

type Section = ReturnType<typeof sectionsOf>[number];

const clampLen = (bars: number): number => Math.min(512, Math.max(1, Math.round(Number(bars)) || 1));

function editTimeline(fn: (t: Timeline, sections: Section[], total: number) => Timeline | null) {
  store.updatePatch((p) => {
    const lanes = lanesOf(p.song, arrangeTracks(p).map((m) => m.id));
    const total = Math.max(songTotalBars(p.song), lanesTotalBars(lanes));
    const { automation, loop, markers: _m, ...rest } = p.song;
    const markers = markersOf(p.song);
    const next = fn({ lanes, markers, ...(automation ? { automation } : {}), ...(loop ? { loop } : {}) }, sectionsOf(markers, total), total);
    if (!next || lanesTotalBars(next.lanes) > MAX_SONG_BARS) return p;
    const marks = normalizeMarkers(next.markers);
    return { ...p, song: compileLanes(p, next.lanes, { ...rest, ...(marks ? { markers: marks } : { parts: [] }), ...(next.loop ? { loop: next.loop } : {}), ...(next.automation ? { automation: next.automation } : {}) }) };
  });
}

/** Change only what a section is called or looks like. */
function editMarker(id: string, fn: (m: SongMarker) => SongMarker) {
  store.updatePatch((p) => {
    const old = markersOf(p.song);
    if (!old.some((m) => m.id === id)) return p;
    const markers = normalizeMarkers(old.map((m) => (m.id === id ? fn(m) : m)));
    if (JSON.stringify(markers) === JSON.stringify(old)) return p;
    const { auto: _auto, ...song } = p.song; // (a hand edit: the user's arrangement now)
    return { ...p, song: { ...song, markers } };
  });
}

export function renameSection(id: string, name: string) {
  editMarker(id, (m) => ({ ...m, name: String(name).trim().slice(0, 24) || m.name }));
}

/** A colour like "#ff8f2e", or null for none. */
export function setSectionColor(id: string, color: string | null) {
  editMarker(id, ({ color: _old, ...m }) => (color ? { ...m, color } : m));
}

/** Longer: what plays at its end plays on. Shorter: its last bars are taken out. */
export function setSectionBars(id: string, bars: number) {
  const n = clampLen(bars);
  editTimeline((t, sections) => {
    const s = sections.find((x) => x.id === id);
    if (!s || n === s.len) return null;
    const end = s.start + s.len;
    if (s.empty) return { ...t, markers: t.markers.map((m) => (m.start >= end ? { ...m, start: m.start + n - s.len } : m)) };
    return n > s.len ? insertBars(t, end, n - s.len, true) : removeBars(t, s.start + n, end);
  });
}

/** A new, empty section after this one (null: at the start of the song). */
export function insertSection(afterId: string | null, bars: number) {
  const n = clampLen(bars);
  editTimeline((t, sections) => {
    const after = afterId ? sections.find((x) => x.id === afterId) : undefined;
    if (afterId && !after) return null;
    const at = after ? after.start + after.len : 0;
    const names = t.markers.map((m) => m.name);
    const opened = insertBars(t, at, n);
    return { ...opened, markers: [...opened.markers, { id: newId('sec'), name: names.includes('New section') ? nextName('New section', names) : 'New section', start: at }] };
  });
}

/** Start a new section at this bar; the clips stay as they are. */
export function splitSection(bar: number) {
  const at = Math.round(Number(bar));
  editTimeline((t) => {
    if (!(at > 0) || at > MAX_SONG_BARS || t.markers.some((m) => m.start === at)) return null;
    const names = t.markers.map((m) => m.name);
    const from = t.markers.filter((m) => m.start < at).pop();
    return { ...t, markers: [...t.markers, { id: newId('sec'), name: nextName(from?.name ?? 'Section', names), start: at, ...(from?.color ? { color: from.color } : {}) }] };
  });
}

/** Take the border at this section's start away: it becomes part of the one before. */
export function joinSection(id: string) {
  editTimeline((t) => (t.markers.length > 1 && t.markers[0].id !== id && t.markers.some((m) => m.id === id) ? { ...t, markers: t.markers.filter((m) => m.id !== id) } : null));
}

export function duplicateSection(id: string) {
  editTimeline((t, sections) => {
    const s = sections.find((x) => x.id === id);
    if (!s || s.empty) return null;
    const end = s.start + s.len;
    const copied = copyBars(t, s.start, end);
    return { ...copied, markers: [...copied.markers, { id: newId('sec'), name: nextName(s.name, t.markers.map((m) => m.name)), start: end, ...(s.color ? { color: s.color } : {}) }] };
  });
}

export function deleteSection(id: string) {
  editTimeline((t, sections) => {
    const s = sections.find((x) => x.id === id);
    if (!s) return null;
    return removeBars(s.empty ? { ...t, markers: t.markers.filter((m) => m.id !== id) } : t, s.start, s.start + s.len);
  });
}

// ---- Knob automation (lanes over the song's bars). Each action is one undo step. ----

const setLanes = (p: Patch, lanes: AutoLane[]): Patch => {
  const { automation: _old, ...rest } = p.song;
  return { ...p, song: lanes.length ? { ...rest, automation: lanes } : rest };
};

const knobOf = (p: Patch, l: AutoLane) => autoKnob(l.module, p.modules.find((m) => m.id === l.module)?.type, l.param);

/** Automate a knob: a lane seeded with one point at bar 0 holding the knob's current value (the existing lane when there is one). Turns the song on when it has sections. Returns the lane id, or null when the param is not an automatable knob. */
export function addAutomation(moduleId: string, param: string): string | null {
  const p0 = store.get().patch;
  const ch = channelOf(moduleId);
  const mod = p0.modules.find((m) => m.id === (ch ?? moduleId));
  const def = autoKnob(moduleId, mod?.type, param);
  if ((!mod && (ch === null || !idFits(moduleId, () => false))) || !def) return null;
  const existing = p0.song.automation?.find((l) => l.module === moduleId && l.param === param);
  if (existing) return existing.id;
  const id = newId('auto');
  store.updatePatch((p) => {
    const from: object = ch === null ? mod!.params : ch === FX ? fxState(p) : ch === MASTER ? p.master : channelState(p, ch);
    const cur = Number((from as Record<string, unknown>)[param]);
    const points = cleanPoints([{ bar: 0, v: Number.isFinite(cur) ? cur : def.def }], def.min, def.max);
    const next = setLanes(p, [...(p.song.automation ?? []), { id, module: moduleId, param, points }]);
    return p.song.parts.length ? { ...next, song: { ...next.song, enabled: true } } : next;
  });
  return id;
}

export function removeAutomation(laneId: string) {
  store.updatePatch((p) => {
    const lanes = p.song.automation;
    if (!lanes?.some((l) => l.id === laneId)) return p;
    return setLanes(p, lanes.filter((l) => l.id !== laneId));
  });
}

/** Replace a lane's points (clamped to the knob's range, sorted, one per bar). Array.from: a list arriving from QML is an array-like sequence object, not an Array. */
export function setAutomationPoints(laneId: string, points: AutoPoint[]) {
  store.updatePatch((p) => {
    const lanes = p.song.automation;
    const lane = lanes?.find((l) => l.id === laneId);
    const range = lane && knobOf(p, lane);
    if (!lanes || !lane || !range) return p;
    return setLanes(p, lanes.map((l) => (l === lane ? { ...l, points: cleanPoints(Array.from(points), range.min, range.max) } : l)));
  });
}

/** Put a freehand stroke (a point per 1/16 bar) into a lane. */
export function drawAutomation(laneId: string, stroke: AutoPoint[]) {
  const p = store.get().patch;
  const lane = p.song.automation?.find((l) => l.id === laneId);
  const def = lane && knobOf(p, lane);
  if (!lane || !def) return;
  setAutomationPoints(laneId, drawPoints(lane.points, Array.from(stroke), def.min, def.max, def.curve === 'exp'));
}

/** Delete all points of a lane (the lane stays, silent). */
export function clearAutomation(laneId: string) {
  setAutomationPoints(laneId, []);
}

/** Collapse / expand a lane in the Arrange view. */
export function setAutomationCollapsed(laneId: string, collapsed: boolean) {
  store.updatePatch((p) => {
    const lanes = p.song.automation;
    if (!lanes?.some((l) => l.id === laneId)) return p;
    return setLanes(p, lanes.map((l) => {
      if (l.id !== laneId) return l;
      const { collapsed: _c, ...rest } = l;
      return collapsed ? { ...rest, collapsed: true as const } : rest;
    }));
  });
}

/** While a user drags an automated knob its lane is held: left out of the engine patch. Transient (not saved, not undoable). */
export function holdAutomation(laneId: string, held: boolean) {
  const cur = store.get().heldLanes;
  if (cur.has(laneId) === held) return;
  const next = new Set(cur);
  if (held) next.add(laneId);
  else next.delete(laneId);
  store.set({ heldLanes: next });
}

/** The lane automating this knob, if any. */
export function automationLaneFor(moduleId: string, param: string): string | null {
  return store.get().patch.song.automation?.find((l) => l.module === moduleId && l.param === param)?.id ?? null;
}
