import { describe, expect, it } from 'vitest';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { songTracks } from '../src/core/song';
import { inOrder } from '../src/core/trackOrder';
import type { ModuleState, ModuleType } from '../src/core/types';
import { toEnginePatch } from '../src/engine-client/protocol';
import { arrangeView } from '../src/logic/arrange';
import { mixerTracks } from '../src/logic/mixer';
import { addModule, randomizeAll, removeModule, rollPart, undo } from '../src/state/actions';
import { moveTrack, resetTrackOrder } from '../src/state/songActions';
import { store } from '../src/state/store';

const patch = () => store.get().patch;
const labels = () => arrangeView(patch()).tracks.map((t) => t.label);
const ids = () => arrangeView(patch()).tracks.map((t) => t.id);

function rack(types: ModuleType[]): ModuleState[] {
  const p = createEmptyPatch();
  const made = types.map((t, i) => createModule(t, i * 300, 0));
  p.modules.push(...made);
  store.replacePatch(p);
  return made;
}

describe('the order of the parts', () => {
  it('is the usual one until a part is moved', () => {
    rack(['pad', 'bass', 'drums']);
    expect(labels()).toEqual(['Drum Machine', 'Bass', 'Pad']);
    expect(arrangeView(patch()).ownOrder).toBe(false);
  });

  it('is the user\'s own after that, one undo step at a time', () => {
    const [pad, bass] = rack(['pad', 'bass', 'drums', 'lead']);
    moveTrack(pad.id, 0);
    expect(labels()).toEqual(['Pad', 'Drum Machine', 'Bass', 'Lead Synth']);
    moveTrack(bass.id, 3);
    expect(labels()).toEqual(['Pad', 'Drum Machine', 'Lead Synth', 'Bass']);
    undo();
    expect(labels()).toEqual(['Pad', 'Drum Machine', 'Bass', 'Lead Synth']);
    moveTrack(pad.id, 99); // (past the end is the end) and so the usual order again: nothing to keep
    expect(patch().trackOrder).toBeUndefined();
    moveTrack('nobody', 0);
    expect(patch().trackOrder).toBeUndefined();
  });

  it('does not rename the parts, and the mixer stands the same way', () => {
    rack(['drums', 'bass', 'bass']);
    const [, one, two] = ids();
    expect(labels()).toEqual(['Drum Machine', 'Bass 1', 'Bass 2']);
    moveTrack(two, 0);
    expect(labels()).toEqual(['Bass 2', 'Drum Machine', 'Bass 1']);
    moveTrack(one, 0);
    expect(labels()).toEqual(['Bass 1', 'Bass 2', 'Drum Machine']);
    const mixer = mixerTracks(patch()).filter((t) => t.type !== 'rest');
    expect(mixer.map((t) => t.label)).toEqual(labels().filter((l) => mixer.some((t) => t.label === l)));
  });

  it('gives a new part the place after the one it usually follows', () => {
    const [drums, pad] = rack(['drums', 'pad']);
    moveTrack(pad.id, 0);
    const lead = addModule('lead', 900, 0);
    expect(ids()).toEqual([pad.id, drums.id, lead]);
    removeModule(drums.id);
    expect(ids()).toEqual([pad.id, lead]);
  });

  it('stays when parts are replaced', () => {
    randomizeAll('melodic');
    const before = arrangeView(patch()).tracks;
    const last = before[before.length - 1];
    moveTrack(last.id, 0);
    const top = arrangeView(patch()).tracks[0].type;
    rollPart('bass', 'replace');
    expect(arrangeView(patch()).tracks[0].type).toBe(top);
    expect(new Set(ids()).size).toBe(ids().length);
    expect(ids().length).toBe(songTracks(patch()).length);
  });

  it('gives the heir of a replaced bass its place', () => {
    const [, bass] = rack(['drums', 'bass', 'pad']);
    moveTrack(bass.id, 0);
    rollPart('bass', 'replace');
    const first = patch().modules.find((m) => m.id === ids()[0])!;
    expect(['bass', 'acidseq']).toContain(first.type);
  });

  it('comes back from a file, without what does not belong in it', () => {
    const [pad, , drums] = rack(['pad', 'bass', 'drums']);
    moveTrack(pad.id, 0);
    const file = JSON.parse(serializePatch(patch()));
    const load = (p: unknown) => parsePatch(JSON.stringify(p));
    expect(load(file).trackOrder).toEqual(patch().trackOrder);
    expect(load({ ...file, trackOrder: [drums.id, 'gone', 7, 'rack:main', drums.id, null] }).trackOrder).toEqual([drums.id]);
    for (const bad of ['x', {}, [], [1], null]) expect('trackOrder' in load({ ...file, trackOrder: bad })).toBe(false);
    resetTrackOrder();
    expect(labels()).toEqual(['Drum Machine', 'Bass', 'Pad']);
    const p = patch();
    resetTrackOrder();
    expect(patch()).toBe(p);
  });

  it('changes nothing in what is played', () => {
    const [pad] = rack(['pad', 'bass', 'drums']);
    const before = JSON.stringify(toEnginePatch(patch()));
    moveTrack(pad.id, 0);
    expect(JSON.stringify(toEnginePatch(patch()))).toBe(before);
    expect(inOrder(patch(), songTracks(patch()))[0].id).toBe(pad.id);
  });
});
