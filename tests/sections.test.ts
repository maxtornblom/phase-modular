import { beforeEach, describe, expect, it } from 'vitest';
import '../src/logic/entry';
import { copyBars, insertBars, markersFromParts, normalizeMarkers, removeBars, type Timeline } from '../src/core/arrangement';
import { automationValueAt, drawPoints, spliceLane, thinPoints } from '../src/core/automation';
import { clipPreview } from '../src/core/clipPreview';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { moduleNotes } from '../src/core/midi';
import type { AutoLane, Clip, Patch } from '../src/core/types';
import { arrangeView } from '../src/logic/arrange';
import { randomizeAll, undo } from '../src/state/actions';
import * as song from '../src/state/songActions';
import { store } from '../src/state/store';

const auto = (points: AutoLane['points']): AutoLane => ({ id: 'a', module: 't', param: 'level', points });
const at = (l: AutoLane, bar: number) => automationValueAt(l, bar * 16)!;
const same = (a: AutoLane, from: number, b: AutoLane, to: number, len: number) => {
  for (let x = 0; x < len - 1 / 64; x += 1 / 8) expect(at(b, to + x), `bar ${to + x}`).toBeCloseTo(at(a, from + x), 9);
};
const clip = (start: number, len: number, more: Partial<Clip> = {}): Clip => ({ start, len, ...more });
const base = (): Timeline => ({
  lanes: { t: [clip(0, 16, { fadeIn: 2 })], u: [clip(4, 8, { variant: 'v', fadeIn: 1, fadeOut: 1 })], w: [clip(8, 8)] },
  markers: [{ id: 'a', name: 'Intro', start: 0 }, { id: 'b', name: 'Drop', start: 8 }],
  automation: [auto([{ bar: 0, v: 0 }, { bar: 16, v: 1 }]), { ...auto([{ bar: 6, v: 0.2, hold: true }, { bar: 9, v: 0.9 }]), id: 'h' }],
  loop: { start: 8, len: 8 },
});

describe('bars in, out and again', () => {
  it('opens bars: a clip over them is cut, everything after moves', () => {
    const t = base();
    const o = insertBars(t, 8, 4);
    expect(o.lanes.t).toEqual([clip(0, 8, { fadeIn: 2 }), clip(12, 8)]);
    expect(o.lanes.u).toEqual([clip(4, 4, { variant: 'v', fadeIn: 1 }), clip(12, 4, { variant: 'v', fadeOut: 1 })]);
    expect(o.lanes.w).toEqual([clip(12, 8)]);
    expect(o.markers.map((m) => m.start)).toEqual([0, 12]);
    expect(o.loop).toEqual({ start: 12, len: 8 });
    for (const i of [0, 1]) {
      same(t.automation![i], 0, o.automation![i], 0, 8);
      same(t.automation![i], 8, o.automation![i], 12, 12);
    }
    expect(at(o.automation![0], 10)).toBeCloseTo(0.5, 6); // the value at the cut stays through the gap
  });

  it('stretches what reaches the end of a section', () => {
    const o = insertBars(base(), 8, 4, true);
    expect(o.lanes.t).toEqual([clip(0, 20, { fadeIn: 2 })]);
    expect(o.lanes.u[0].len).toBe(12);
    expect(o.lanes.w).toEqual([clip(12, 8)]);
  });

  it('takes bars out without a gap', () => {
    const t = base();
    const o = removeBars(t, 4, 8);
    expect(o.lanes.t).toEqual([clip(0, 12, { fadeIn: 2 })]);
    expect(o.lanes.u).toEqual([clip(4, 4, { variant: 'v', fadeOut: 1 })]);
    expect(o.lanes.w).toEqual([clip(4, 8)]);
    expect(o.markers).toEqual([{ id: 'a', name: 'Intro', start: 0 }, { id: 'b', name: 'Drop', start: 4 }]);
    expect(o.loop).toEqual({ start: 4, len: 8 });
    for (const i of [0, 1]) {
      same(t.automation![i], 0, o.automation![i], 0, 4);
      same(t.automation![i], 8, o.automation![i], 4, 12);
    }
  });

  it('opening bars and taking them out again leaves the song as it was', () => {
    const t = base();
    const o = removeBars(insertBars(t, 8, 4, true), 8, 12);
    expect(o.lanes).toEqual(t.lanes);
    expect(o.markers).toEqual(t.markers);
    for (const i of [0, 1]) same(t.automation![i], 0, o.automation![i], 0, 24);
  });

  it('repeats bars with their automation', () => {
    const t = base();
    const o = copyBars(t, 0, 8);
    expect(o.lanes.t).toEqual([clip(0, 24, { fadeIn: 2 })]);
    expect(o.lanes.u).toEqual([clip(4, 4, { variant: 'v', fadeIn: 1 }), clip(12, 8, { variant: 'v', fadeIn: 1, fadeOut: 1 })]);
    expect(o.lanes.w).toEqual([clip(16, 8)]);
    for (const i of [0, 1]) {
      same(t.automation![i], 0, o.automation![i], 0, 8);
      same(t.automation![i], 0, o.automation![i], 8, 8);
      same(t.automation![i], 8, o.automation![i], 16, 12);
    }
  });

  it('a loop inside removed bars is gone', () => {
    expect(removeBars(base(), 8, 16).loop).toBeUndefined();
  });

  it('a full lane keeps the points of the user', () => {
    const pts = Array.from({ length: 1023 }, (_, i) => ({ bar: i / 16, v: (i % 7) / 7 }));
    const o = spliceLane(auto(pts), [{ from: 0, to: 5.03 }, { from: 5.03, gap: 4 }, { from: 5.03 }]);
    expect(o.points.length).toBe(1023);
  });
});

describe('sections of a song', () => {
  const p = () => store.get().patch;
  const marks = () => arrangeView(p()).markers.map((m) => `${m.name}@${m.start}+${m.len}`);
  const id = (name: string) => arrangeView(p()).markers.find((m) => m.name === name)!.id;
  const starts = (i: number) => arrangeView(p()).lanes[arrangeView(p()).tracks[i].id].map((c) => [c.start, c.len]);

  beforeEach(() => {
    const patch: Patch = { ...createEmptyPatch(), modules: [createModule('drums', 0, 0), createModule('bass', 0, 0), createModule('lead', 0, 0), createModule('pad', 0, 0)] };
    store.replacePatch(patch);
    song.autoArrangeSong();
  });

  it('fills, second halves and clip edges are no sections of their own', () => {
    const part = (name: string, bars: number) => ({ id: name + bars, name, bars, muted: [] });
    const parts = [part('Groove', 7), part('Fill', 1), part('Full', 8), part('Full +', 8), part('Part 5', 4), part('Break', 4)];
    expect(markersFromParts({ enabled: true, parts }).map((m) => [m.name, m.start])).toEqual([['Groove', 0], ['Full', 8], ['Part 5', 24], ['Break', 28]]);
    expect(markersFromParts({ enabled: true, parts, lanes: {} }).map((m) => [m.name, m.start])).toEqual([['Groove', 0], ['Full', 8], ['Break', 28]]);
  });

  it('a clip edit leaves the sections alone', () => {
    const before = marks();
    const { lanes, tracks } = arrangeView(p());
    song.commitLanes({ ...lanes, [tracks[0].id]: [clip(0, 3), clip(5, 20)] });
    expect(marks()).toEqual(before);
    expect(p().song.parts.some((x) => /^Part/.test(x.name))).toBe(false);
  });

  it('rename and colour: saved, and one undo step', () => {
    song.renameSection(id('Drop'), '  Big one ');
    song.setSectionColor(id('Big one'), '#ff8f2e');
    const back = parsePatch(serializePatch(p()));
    expect(back.song.markers!.find((m) => m.name === 'Big one')!.color).toBe('#ff8f2e');
    undo();
    undo();
    expect(marks()).toContain('Drop@16+16');
    expect(p().song.markers).toBeUndefined();
  });

  it('longer, shorter, new, twice, gone', () => {
    const total = () => arrangeView(p()).total;
    const t0 = total();
    song.setSectionBars(id('Build'), 12);
    expect(marks().slice(0, 3)).toEqual(['Intro@0+8', 'Build@8+12', 'Drop@20+16']);
    expect(total()).toBe(t0 + 4);
    song.setSectionBars(id('Build'), 8);
    expect(total()).toBe(t0);
    song.insertSection(id('Build'), 4);
    expect(marks().slice(1, 4)).toEqual(['Build@8+8', 'New section@16+4', 'Drop@20+16']);
    expect(starts(1)).toEqual([[8, 8], [20, 16], [44, 16]]);
    song.duplicateSection(id('Drop'));
    expect(marks()).toContain('Drop 3@36+16'); // "Drop 2" is taken
    expect(total()).toBe(t0 + 20);
    song.deleteSection(id('Drop 3'));
    song.deleteSection(id('New section'));
    expect(total()).toBe(t0);
    for (let i = 0; i < 6; i++) undo();
    expect(marks()).toEqual(['Intro@0+8', 'Build@8+8', 'Drop@16+16', 'Breakdown@32+8', 'Drop 2@40+16', 'Outro@56+8']);
  });

  it('an empty section after the end waits for clips; borders come and go', () => {
    song.insertSection(id('Outro'), 8);
    expect(arrangeView(p()).markers.pop()).toMatchObject({ name: 'New section', start: 64, len: 8, empty: true });
    song.deleteSection(id('New section'));
    song.splitSection(20);
    expect(marks()).toContain('Drop 3@20+12');
    song.joinSection(id('Drop 3'));
    expect(marks()).toContain('Drop@16+16');
  });

  it('deleting every section empties the song', () => {
    for (let n = arrangeView(p()).markers.length; n > 0; n--) song.deleteSection(arrangeView(p()).markers[0].id);
    expect(p().song.parts).toEqual([]);
    expect(p().song.markers).toBeUndefined();
  });

  it('auto-arrange and clear start over', () => {
    song.renameSection(id('Drop'), 'X');
    song.clearSong();
    expect(p().song.markers).toBeUndefined();
    song.autoArrangeSong();
    expect(marks()).toContain('Drop@16+16');
  });

  it('works on a generated song with fills, variations and automation', () => {
    for (const style of ['melodic', 'minimal', 'trance', 'ambient']) {
      randomizeAll(style);
      if (!p().song.parts.length) continue;
      const v = arrangeView(p());
      const s = v.markers[1];
      song.duplicateSection(s.id);
      const w = arrangeView(p());
      expect(w.total).toBe(v.total + s.len);
      song.deleteSection(w.markers[2].id);
      const x = arrangeView(p());
      expect(x.total).toBe(v.total);
      for (const l of v.automation) {
        const now = x.automation.find((y) => y.id === l.id)!;
        for (let b = 0; b < v.total; b += 0.5) expect(at(now as AutoLane, b)).toBeCloseTo(at(l as AutoLane, b), 6);
      }
    }
  });

  it('markers from a file are checked', () => {
    expect(normalizeMarkers([{ start: 8, name: 'B', color: 'red' }, { start: 4, name: '', id: 'x' }, null, { start: 'a' }, { start: 8, name: 'C', id: 'x' }])).toMatchObject([{ id: 'x', name: 'Section', start: 0 }, { name: 'C', start: 8 }]);
    expect(normalizeMarkers([])).toBeUndefined();
  });
});

describe('freehand automation', () => {
  it('thins a straight stroke to its ends, on exp knobs by ratio', () => {
    const line = Array.from({ length: 65 }, (_, i) => ({ bar: i / 16, v: i / 64 }));
    expect(thinPoints(line, 0, 1, false)).toHaveLength(2);
    const wave = Array.from({ length: 65 }, (_, i) => ({ bar: i / 16, v: 0.5 + 0.4 * Math.sin(i / 8) }));
    const thin = thinPoints(wave, 0, 1, false);
    expect(thin.length).toBeLessThan(30);
    for (const q of wave) expect(Math.abs(at(auto(thin), q.bar) - q.v)).toBeLessThan(0.0121);
    const sweep = Array.from({ length: 65 }, (_, i) => ({ bar: i / 16, v: 20 * 1000 ** (i / 64) }));
    expect(thinPoints(sweep, 20, 20000, true).length).toBeGreaterThan(4);
  });

  it('leaves the curve around the stroke alone', () => {
    const old = [{ bar: 0, v: 0 }, { bar: 16, v: 1 }];
    const out = drawPoints(old, [{ bar: 4, v: 0.9 }, { bar: 5, v: 0.9 }], 0, 1, false);
    same(auto(old), 0, auto(out), 0, 3.9);
    same(auto(old), 6, auto(out), 6, 12);
    expect(at(auto(out), 4.5)).toBeCloseTo(0.9, 9);
  });
});

describe('clip previews', () => {
  it('drum hits are those of the MIDI export', () => {
    randomizeAll('melodic');
    const p = store.get().patch;
    for (const m of p.modules.filter((x) => x.type === 'drums' || x.type === 'bass' || x.type === 'lead')) {
      const v = clipPreview(p, m.id)!;
      expect(v.steps % 16, m.type).toBe(0);
      expect(v.notes.length, m.type).toBe(moduleNotes(p, m, v.steps / 16).length);
      for (const n of v.notes) expect(n[1] >= 0 && n[1] <= 1 && n[0] < v.steps).toBe(true);
    }
  });

  it('variations, Euclid rhythms and parts without a drawing', () => {
    randomizeAll('melodic');
    const p = store.get().patch;
    const drums = p.modules.find((m) => m.type === 'drums' || m.type === 'drumseq')!; // (some racks play their drums from a sequencer)
    const fill = drums.variants?.find((v) => v.from?.how === 'fill');
    if (fill) expect(JSON.stringify(clipPreview(p, drums.id, fill.id))).not.toBe(JSON.stringify(clipPreview(p, drums.id)));
    const clock = createModule('clock', 0, 0);
    const eu = { ...createModule('euclid', 0, 0), params: { pulses: 3, steps: 8, rotate: 0, prob: 1 } };
    const q: Patch = { ...createEmptyPatch(), modules: [clock, eu], cables: [{ id: 'c', from: { module: clock.id, port: 's8' }, to: { module: eu.id, port: 'clk' } }] };
    expect(clipPreview(q, eu.id)).toMatchObject({ steps: 16, notes: [[0, 0.5, 1, 0.9], [6, 0.5, 1, 0.9], [12, 0.5, 1, 0.9]] });
    expect(clipPreview({ ...q, cables: [] }, eu.id)).toBeNull();
    expect(clipPreview(q, 'nobody')).toBeNull();
  });
});
