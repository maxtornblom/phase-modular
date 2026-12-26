import { beforeEach, describe, expect, it } from 'vitest';
import { addRack, duplicateRack, loadPatch, removeRack, renameRack, rollPart, toggleTrackSolo, randomizeAll } from '../src/state/actions';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { toEnginePatch } from '../src/engine-client/protocol';
import { setRackView } from '../src/state/rackView';
import { store } from '../src/state/store';

const patch = () => store.get().patch;
const inRack = (rack: string | undefined) => patch().modules.filter((m) => m.rack === rack);

describe('racks', () => {
  beforeEach(() => {
    setRackView('main');
    loadPatch(createEmptyPatch());
  });

  it('adds a rack with its own Output and shows it', () => {
    const id = addRack();
    expect(patch().racks).toEqual([{ id, name: 'Rack 2' }]);
    expect(inRack(id).map((m) => m.type)).toEqual(['output']);
  });

  it('renames any rack, keeps the names through Random and a file, and never hands out a name twice', () => {
    const two = addRack();
    const three = addRack();
    renameRack('main', '  Drums ');
    renameRack(three, 'Sky');
    renameRack(three, '   ');
    randomizeAll('minimal');
    const names = (p = patch()) => [p.firstRack, ...(p.racks ?? []).map((r) => r.name)];
    expect(names()).toEqual(['Drums', 'Rack 2', 'Sky']);
    expect(names(parsePatch(serializePatch(patch())))).toEqual(['Drums', 'Rack 2', 'Sky']);
    renameRack(three, 'Rack 3');
    removeRack(two);
    addRack();
    expect(names()).toEqual(['Drums', 'Rack 3', 'Rack 4']);
  });

  it('generators only touch the rack on screen', () => {
    randomizeAll('minimal');
    const first = inRack(undefined).map((m) => m.id).sort();
    const id = addRack();
    rollPart('drums', 'replace');
    expect(inRack(undefined).map((m) => m.id).sort()).toEqual(first);
    expect(inRack(id).some((m) => m.type === 'drums')).toBe(true);
    // the new rack's drums are cabled to its own output, not the first rack's
    const ids = new Set(inRack(id).map((m) => m.id));
    expect(patch().cables.filter((c) => ids.has(c.from.module)).every((c) => ids.has(c.to.module))).toBe(true);
  });

  it('survives save/load and deleting a rack removes its modules', () => {
    const id = addRack();
    rollPart('bass', 'replace');
    const round = parsePatch(serializePatch(patch()));
    expect(round.racks).toEqual(patch().racks);
    expect(round.modules.filter((m) => m.rack === id).length).toBe(inRack(id).length);
    removeRack(id);
    expect(patch().racks).toEqual([]);
    expect(inRack(id)).toEqual([]);
  });

  it('duplicates a rack with new ids', () => {
    const id = addRack();
    rollPart('drums', 'replace');
    duplicateRack(id);
    expect(patch().racks).toHaveLength(2);
    const copy = patch().racks![1].id;
    expect(inRack(copy).map((m) => m.type).sort()).toEqual(inRack(id).map((m) => m.type).sort());
    expect(inRack(copy).every((m) => !inRack(id).some((o) => o.id === m.id))).toBe(true);
  });

  it('soloing a rack silences the other racks on the way to the engine', () => {
    randomizeAll('minimal');
    const id = addRack();
    rollPart('drums', 'replace');
    toggleTrackSolo(`rack:${id}`);
    const e = toEnginePatch(patch());
    const level = (rack: string | undefined) => patch().modules.filter((m) => m.rack === rack && m.type === 'drums').map((m) => e.modules.find((x) => x.id === m.id)!.params.level);
    expect(level(undefined).every((l) => l === 0)).toBe(true);
    expect(level(id).every((l) => (l as number) > 0)).toBe(true);
  });
});
