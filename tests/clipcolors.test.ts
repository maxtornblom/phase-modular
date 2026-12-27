import { describe, expect, it } from 'vitest';
import { insertBars, normalizeClips, placeClip, splitAt } from '../src/core/arrangement';
import { createEmptyPatch, createModule } from '../src/core/patch';
import { normalizeSong } from '../src/core/song';
import { toEnginePatch } from '../src/engine-client/protocol';
import { commitLanes, setClipsColor, setClipsFade } from '../src/state/songActions';
import { store } from '../src/state/store';

const red = '#ff6b6b';

function song() {
  const p = createEmptyPatch();
  const bass = createModule('bass', 0, 0);
  p.modules.push(bass);
  store.replacePatch(p);
  commitLanes({ [bass.id]: [{ start: 0, len: 4 }, { start: 4, len: 4 }] });
  return bass.id;
}
const clips = (id: string) => store.get().patch.song.lanes![id];

describe('clip colours', () => {
  it('belong to the chosen clips, and can be taken away again', () => {
    const id = song();
    setClipsColor([{ track: id, start: 4 }], red);
    expect(clips(id).map((c) => c.color)).toEqual([undefined, red]);
    setClipsFade([{ track: id, start: 4 }], { fadeIn: 2 });
    expect(clips(id)[1]).toMatchObject({ color: red, fadeIn: 2 });
    setClipsColor([{ track: id, start: 0 }, { track: id, start: 4 }], null);
    expect(clips(id).every((c) => !('color' in c))).toBe(true);
  });

  it('stay with a clip that is split, covered or pushed aside', () => {
    const one = [{ start: 0, len: 8, color: red }];
    expect(splitAt(one, 4).map((c) => c.color)).toEqual([red, red]);
    expect(placeClip(one, { start: 2, len: 2 }).map((c) => c.color)).toEqual([red, undefined, red]);
    expect(insertBars({ lanes: { a: one }, markers: [] }, 4, 2).lanes.a.map((c) => c.color)).toEqual([red, red]);
  });

  it('come back from a file, and only real colours do', () => {
    const id = song();
    setClipsColor([{ track: id, start: 0 }], red);
    const back = normalizeSong(JSON.parse(JSON.stringify(store.get().patch.song)), new Set([id]));
    expect(back.lanes![id].map((c) => c.color)).toEqual([red, undefined]);
    for (const bad of ['red', '#fff', 'url(x)', 7, null, {}]) expect('color' in normalizeClips([{ start: 0, len: 1, color: bad as string }])[0]).toBe(false);
  });

  it('change nothing in what is played', () => {
    const id = song();
    // (the parts between two clip edges get their names anew at every edit; nobody hears or sees those)
    const played = () => JSON.stringify(toEnginePatch(store.get().patch), (k, v) => (k === 'name' ? undefined : v));
    const before = played();
    setClipsColor([{ track: id, start: 0 }], red);
    expect(played()).toBe(before);
  });
});
