import { beforeEach, describe, expect, it } from 'vitest';
import { automationValueAt, moveClipPoints, type ClipShift } from '../src/core/automation';
import { splitAt, type Lanes } from '../src/core/arrangement';
import { createEmptyPatch, createModule } from '../src/core/patch';
import type { AutoLane, AutoPoint, ModuleState, Patch } from '../src/core/types';
import { undo } from '../src/state/actions';
import { commitLanes } from '../src/state/songActions';
import { store } from '../src/state/store';

const lane = (points: AutoPoint[]): AutoLane => ({ id: 'a1', module: 't', param: 'level', points });
const mv = (start: number, len: number, to: number, copy = false): ClipShift => ({ start, len, to, copy });
const at = (l: AutoLane, bar: number) => automationValueAt(l, bar * 16)!;
const EDGE = 1 / 64;
/** `b` over [to, to+len) sounds as `a` over [from, from+len); with from === to it is "unchanged there". */
function same(a: AutoLane, from: number, b: AutoLane, to: number, len: number) {
  for (let x = 0; x < len - EDGE; x += 1 / 8) expect(at(b, to + x), `bar ${to + x}`).toBeCloseTo(at(a, from + x), 9);
}

describe('moveClipPoints', () => {
  // flat 0.5, a shape inside bars 4..8, flat 0.5 again
  const shape = () => lane([{ bar: 0, v: 0.5 }, { bar: 4, v: 0.5 }, { bar: 5, v: 1 }, { bar: 6, v: 0.2 }, { bar: 8 - EDGE, v: 0.5 }]);

  it('moves the points of a region', () => {
    const l = shape();
    const out = moveClipPoints(l, [mv(4, 4, 12)]);
    same(l, 4, out, 12, 4);
    expect(out.points.map((p) => p.bar)).toContain(13);
    expect(out.points.some((p) => p.bar === 5 || p.bar === 6)).toBe(false);
    same(l, 0, out, 0, 4);
    expect(at(out, 20)).toBe(0.5);
  });

  it('copies and leaves the source', () => {
    const l = shape();
    const out = moveClipPoints(l, [mv(4, 4, 12, true)]);
    same(l, 4, out, 4, 4);
    same(l, 4, out, 12, 4);
    same(l, 8, out, 8, 4);
    same(l, 16, out, 16, 4);
  });

  it('overlaps itself by one bar or more', () => {
    const l = shape();
    for (const to of [3, 5, 7]) {
      for (const copy of [false, true]) same(l, 4, moveClipPoints(l, [mv(4, 4, to, copy)]), to, 4);
    }
  });

  it('moves two adjacent clips together', () => {
    const l = lane([{ bar: 0, v: 0 }, { bar: 8, v: 1 }, { bar: 10, v: 0.3 }]);
    const out = moveClipPoints(l, [mv(4, 4, 6), mv(0, 4, 2)]);
    same(l, 0, out, 2, 8);
    expect(at(out, 10)).toBeCloseTo(at(l, 10), 9);
    expect(at(out, 2 + 4)).toBeCloseTo(0.5, 9);
  });

  it('replaces the points of an occupied target', () => {
    const l = lane([{ bar: 1, v: 0.1 }, { bar: 9, v: 0.9 }, { bar: 10, v: 0.8 }]);
    const out = moveClipPoints(l, [mv(0, 4, 8)]);
    same(l, 0, out, 8, 4);
    expect(out.points.filter((p) => p.bar >= 8 && p.bar < 12).map((p) => p.v)).not.toContain(0.9);
    expect(out.points.filter((p) => p.bar >= 8 && p.bar < 12).map((p) => p.v)).not.toContain(0.8);
    same(l, 12, out, 12, 4);
  });

  it('writes the source value into a target that had points', () => {
    const l = lane([{ bar: 0, v: 0.2 }, { bar: 9, v: 0.9 }]);
    const out = moveClipPoints(l, [mv(16, 4, 8)]);
    for (const x of [8, 9, 10, 11]) expect(at(out, x)).toBeCloseTo(0.9, 9);
  });

  it('changes nothing when neither region has points', () => {
    const l = lane([{ bar: 0, v: 0 }, { bar: 32, v: 1 }]);
    expect(moveClipPoints(l, [mv(4, 4, 12)])).toBe(l);
    expect(moveClipPoints(l, [mv(4, 4, 4)])).toBe(l);
    expect(moveClipPoints(lane([]), [mv(4, 4, 12)]).points).toEqual([]);
  });

  it('keeps a ramp across both edges', () => {
    const l = lane([{ bar: 2, v: 0 }, { bar: 6, v: 0.4 }, { bar: 10, v: 1 }]);
    const out = moveClipPoints(l, [mv(4, 4, 20)]);
    same(l, 4, out, 20, 4);
    expect(at(out, 20)).toBeCloseTo(0.2, 9);
    expect(at(out, 24 - EDGE)).toBeCloseTo(at(l, 8 - EDGE), 9);
    // the neighbours of the vacated and of the new region
    for (const x of [2, 3, 4 - EDGE, 8, 9, 10, 15, 20 - EDGE, 24, 30]) expect(at(out, x), `bar ${x}`).toBeCloseTo(at(l, x), 9);
  });

  it('preserves hold', () => {
    const l = lane([{ bar: 0, v: 0.1, hold: true }, { bar: 5, v: 0.7, hold: true }, { bar: 12, v: 0.3 }]);
    const out = moveClipPoints(l, [mv(4, 4, 16)]);
    same(l, 4, out, 16, 4);
    expect(out.points.find((p) => p.bar === 17)).toEqual({ bar: 17, v: 0.7, hold: true });
    for (const x of [0, 3, 8, 11, 12, 15, 20, 30]) expect(at(out, x), `bar ${x}`).toBeCloseTo(at(l, x), 9);
  });

  it('leaves a point on the end edge to what follows', () => {
    const l = lane([{ bar: 1, v: 0.5 }, { bar: 4, v: 0.9 }]);
    const out = moveClipPoints(l, [mv(0, 4, 8)]);
    expect(out.points).toContainEqual({ bar: 4, v: 0.9 });
    expect(out.points).toContainEqual({ bar: 9, v: 0.5 });
    expect(at(out, 12)).toBeCloseTo(0.9, 9); // the neighbour after the target
  });

  it('leaves the lane when the result would not fit', () => {
    const l = lane(Array.from({ length: 1000 }, (_, i) => ({ bar: i / 256, v: i % 2 })));
    expect(moveClipPoints(l, [mv(0, 4, 8, true)])).toBe(l);
  });
});

describe('commitLanes with moves', () => {
  let drums: ModuleState, lead: ModuleState, filter: ModuleState, desk: ModuleState, other: ModuleState, reverb: ModuleState;
  const points = [{ bar: 1, v: 0.5 }, { bar: 2, v: 0.8 }];
  const before: Lanes = {};
  const auto = (id: string) => store.get().patch.song.automation!.find((l) => l.module === id)!;

  beforeEach(() => {
    drums = createModule('drums', 0, 0);
    lead = createModule('lead', 0, 0);
    other = createModule('drums', 0, 0);
    filter = createModule('lowpass', 0, 0);
    desk = createModule('mixer', 0, 0);
    desk.params.part = true;
    reverb = createModule('reverb', 0, 0);
    const cable = (a: ModuleState, b: ModuleState) => ({ id: `${a.id}-${b.id}`, from: { module: a.id, port: 'out' }, to: { module: b.id, port: 'in' } });
    for (const k of Object.keys(before)) delete before[k];
    for (const t of [drums, lead, other]) before[t.id] = [{ start: 0, len: 4 }];
    const empty = createEmptyPatch();
    const patch: Patch = {
      ...empty,
      modules: [drums, lead, other, filter, desk, reverb],
      cables: [cable(lead, filter), cable(filter, desk), cable(desk, reverb), cable(drums, reverb)],
      song: {
        ...empty.song,
        enabled: true,
        automation: [
          { id: 'd1', module: drums.id, param: 'level', points },
          { id: 'd2', module: drums.id, param: 'prob', points },
          { id: 'f', module: filter.id, param: 'cutoff', points: [{ bar: 1, v: 500 }] },
          { id: 'r', module: reverb.id, param: 'mix', points },
        ],
      },
    };
    store.replacePatch(patch);
  });

  const moved = (track: ModuleState) => ({ ...before, [track.id]: [{ start: 8, len: 4 }] });
  const move = (track: ModuleState) => [{ track: track.id, start: 0, len: 4, to: 8, copy: false }];

  it('moves every lane of the part, and undo restores clips and points together', () => {
    commitLanes(before);
    const was = store.get().patch.song;
    commitLanes(moved(drums), move(drums));
    expect(store.get().patch.song.lanes![drums.id]).toEqual([{ start: 8, len: 4 }]);
    for (const l of store.get().patch.song.automation!.filter((x) => x.module === drums.id)) expect(l.points.map((p) => p.bar)).toEqual(expect.arrayContaining([9, 10]));
    expect(auto(filter.id).points).toEqual([{ bar: 1, v: 500 }]);
    expect(auto(reverb.id).points).toEqual(points);
    undo();
    expect(store.get().patch.song).toEqual(was);
  });

  it('moves the lane of a split part and leaves a shared effect', () => {
    commitLanes(moved(lead), move(lead));
    expect(auto(filter.id).points).toContainEqual({ bar: 9, v: 500 });
    expect(auto(reverb.id).points).toEqual(points);
    expect(auto(drums.id).points).toEqual(points);
  });

  it('accepts an array-like list, as QML passes it', () => {
    commitLanes(moved(drums), { 0: move(drums)[0], length: 1 } as unknown as ReturnType<typeof move>);
    expect(auto(drums.id).points).toContainEqual({ bar: 9, v: 0.5 });
  });

  it('leaves the points alone without moves (split, delete, trim, draw)', () => {
    for (const lanes of [{ ...before, [drums.id]: splitAt(before[drums.id], 2) }, { ...before, [drums.id]: [] }]) {
      commitLanes(lanes);
      expect(auto(drums.id).points).toEqual(points);
      expect(auto(filter.id).points).toEqual([{ bar: 1, v: 500 }]);
    }
  });
});
