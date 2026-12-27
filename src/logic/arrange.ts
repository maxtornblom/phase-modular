// The Arrange view: lanes with their clips, the sections and the knob automation.
import { clipEnd, lanesOf, markersOf, placeClip, sectionsOf, splitAt } from '../core/arrangement';
import { autoKnob, automatableParam } from '../core/automation';
import { clipPreview } from '../core/clipPreview';
import { SPECS } from '../core/moduleSpecs';
import { inOrder, trackNames } from './names';
import { soundingTracks } from '../core/audible';
import { rackIds, rackName } from '../core/channels';
import { FX, MASTER, REST, STRIP, channelOf, stripKnobs } from '../core/strips';
import { songTotalBars } from '../core/song';
import { arrangeTracks } from '../core/trackOrder';
import type { ModuleState, Patch } from '../core/types';
import { isVariantModule } from '../engine-client/scenes';
import { store } from '../state/store';
import { faderOf, mixerTracks } from './mixer';

/** A track's level with the range of its knob. A level that is no module knob (a mixer channel) goes 0..2 around 1. */
function levelOf(p: Patch, m: ModuleState) {
  const f = faderOf(p, m) ?? (soundingTracks(p).includes(m) ? { id: STRIP + m.id, param: 'gain' } : null); // (its mixer channel, when its voices share no level)
  if (!f) return null;
  const type = p.modules.find((x) => x.id === f.id)?.type;
  const d = type && SPECS[type].params.find((x) => x.id === f.param);
  return { id: f.id, param: f.param, min: d ? d.min ?? 0 : 0, max: d ? d.max ?? 1 : 2, def: typeof d?.def === 'number' ? d.def : 1 };
}

/** What lanes and knobs belong to: a module, or a channel of the mixer (called like its part). The names are worked out once for all of them. */
function placesIn(p: Patch) {
  const once = <T,>(f: () => T) => {
    let v: T | undefined;
    return () => (v ??= f());
  };
  const inSong = once(() => trackNames(p, inOrder(p, arrangeTracks(p))));
  const inMixer = once(() => trackNames(p, inOrder(p, soundingTracks(p))));
  const byId = once(() => new Map(p.modules.map((m) => [m.id, m])));
  const byType = once(() => {
    const all = new Map<string, string[]>();
    for (const m of p.modules) all.set(m.type, [...(all.get(m.type) ?? []), m.id]);
    return all;
  });
  /** "Bass", or "Bass 2" where the rack has several. */
  const labelOf = (m: ModuleState): string => {
    const same = byType().get(m.type)!;
    return inSong().get(m.id) ?? SPECS[m.type].label + (same.length > 1 ? ' ' + (same.indexOf(m.id) + 1) : '');
  };
  const placeOf = (id: string): { label: string; color: string } | null => {
    const ch = channelOf(id);
    if (ch === FX) return { label: 'Sends', color: '#ff5a1f' };
    if (ch === MASTER) return { label: 'Master', color: '#ff5a1f' };
    if (ch === REST) return { label: 'Rest', color: '#9aa3ad' };
    if (ch?.startsWith('rack:')) return { label: rackName(p, ch.slice(5)), color: '#ff5a1f' };
    const m = byId().get(ch ?? id);
    return m ? { label: (ch !== null && inMixer().get(m.id)) || labelOf(m), color: SPECS[m.type].color } : null;
  };
  return { labelOf, placeOf, typeOf: (id: string) => byId().get(id)?.type };
}

/** Arrange: the tracks (numbered like the mixer's), their clips, the sections, the loop region and the on/off of arrangement playback. */
export function arrangeView(p: Patch) {
  const tracks = inOrder(p, arrangeTracks(p));
  const names = trackNames(p, tracks);
  const ids = tracks.map((t) => t.id);
  const total = songTotalBars(p.song);
  const places = placesIn(p);
  return {
    enabled: p.song.enabled,
    total,
    bpm: p.bpm,
    ownOrder: !!p.trackOrder,
    loop: p.song.loop ?? null,
    parts: p.song.parts.map((x) => ({ id: x.id, name: x.name, bars: x.bars })),
    markers: sectionsOf(markersOf(p.song), total).map((s) => ({ id: s.id, name: s.name, start: s.start, len: s.len, color: s.color ?? '', empty: s.empty })),
    lanes: lanesOf(p.song, ids),
    automation: (p.song.automation ?? []).flatMap((l) => {
      const d = autoKnob(l.module, places.typeOf(l.module), l.param);
      const at = d && places.placeOf(l.module);
      if (!at) return [];
      return [{ id: l.id, module: l.module, param: l.param, label: at.label + ' · ' + d.label.toUpperCase(), color: at.color, min: d.min, max: d.max, exp: d.curve === 'exp', collapsed: !!l.collapsed, points: l.points.map((q) => ({ bar: q.bar, v: q.v, hold: !!q.hold })) }];
    }),
    tracks: tracks.map((t) => {
      return {
        id: t.id,
        type: t.type,
        label: names.get(t.id)!,
        color: SPECS[t.type].color,
        canVary: isVariantModule(t),
        solo: (p.mixer?.solo ?? []).indexOf(t.id) >= 0,
        off: (p.mixer?.off ?? []).indexOf(t.id) >= 0,
        fader: levelOf(p, t),
        variants: (t.variants ?? []).map((v) => ({ id: v.id, name: v.name })),
      };
    }),
  };
}

/** Every knob that can get an automation lane, module by module: those of the tracks first. */
function automatable() {
  const p = store.get().patch;
  const tracks = inOrder(p, arrangeTracks(p));
  const { labelOf, placeOf } = placesIn(p);
  const taken = new Set((p.song.automation ?? []).map((l) => l.module + '\u0000' + l.param));
  const knob = (module: string, group: string, color: string) => (d: { id: string; label: string }) => ({ module, param: d.id, label: d.label, group, color, taken: taken.has(module + '\u0000' + d.id) });
  const mine = (m: ModuleState) => SPECS[m.type].params.filter((d) => automatableParam(m.type, d.id)).map(knob(m.id, labelOf(m), SPECS[m.type].color));
  // the mixer's knobs; a part that has its own LEVEL or PAN is turned there
  const channel = (id: string, leave: string[] = []) => {
    const at = placeOf(STRIP + id)!;
    return stripKnobs(id).filter((k) => !leave.includes(k.id)).map(knob(STRIP + id, id === FX || id === MASTER ? at.label : at.label + ' in the mixer', at.color));
  };
  const strips = mixerTracks(p).flatMap((t) => channel(t.id, [...(t.fader && t.fader.id !== STRIP + t.id ? ['gain'] : []), ...(t.hasPan ? ['pan'] : [])]));
  return [
    ...tracks.flatMap(mine),
    ...strips,
    ...(p.racks?.length ? rackIds(p).flatMap((r) => channel('rack:' + r)) : []),
    ...channel(FX),
    ...channel(MASTER),
    ...p.modules.filter((m) => !tracks.includes(m)).flatMap(mine),
  ];
}

/** How the panel was last set up (lane height, snapping): a matter of this computer, not of the song. */
const VIEW_KEY = 'phase.arrangeView';
const getView = (): Record<string, unknown> => {
  try {
    const v: unknown = JSON.parse(localStorage.getItem(VIEW_KEY) ?? '{}');
    return typeof v === 'object' && v !== null ? (v as Record<string, unknown>) : {};
  } catch {
    return {};
  }
};
const setView = (v: Record<string, unknown>) => {
  try {
    localStorage.setItem(VIEW_KEY, JSON.stringify(v));
  } catch {
    /* not kept then */
  }
};

/** What the panel calls while the pointer works (`phase.arrangement`). */
export const arrangementApi = { placeClip, splitAt, clipEnd, preview: (track: string, variant: string | null) => clipPreview(store.get().patch, track, variant), automatable, getView, setView };
