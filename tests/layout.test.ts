import { describe, expect, it } from 'vitest';
import { GRID, ROW_PITCH, clearBelow, freeSpot, overlapping, tidy } from '../src/core/layout';
import { buildSetup } from '../src/core/generate/setup';
import { GENRES } from '../src/core/genres';
import { PANEL_H, faceOf } from '../src/core/faces';
import { SPECS, panelParams, portOffset } from '../src/core/moduleSpecs';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleType } from '../src/core/types';

const rows = (ms: { y: number }[]) => [...new Set(ms.map((m) => m.y))].sort((a, b) => a - b);

describe('rack layout', () => {
  it('a generated rack stands in even rows without overlaps, the clock first and the output last', () => {
    for (const g of GENRES) {
      const p = buildSetup(createEmptyPatch(), g.id, new Rng(5));
      const ms = p.modules.filter((m) => m.rack !== 'master');
      expect(overlapping(ms), g.id).toBe(false);
      const ys = rows(ms);
      ys.forEach((y, i) => expect(y, g.id).toBe(ys[0] + i * ROW_PITCH));
      const clock = ms.find((m) => m.type === 'clock');
      if (clock) expect([clock.x, clock.y], g.id).toEqual([Math.min(...ms.map((m) => m.x)), ys[0]]);
      const out = ms.find((m) => m.type === 'output')!;
      expect(out.y, g.id).toBe(ys[ys.length - 1]);
      expect(out.x, g.id).toBe(Math.max(...ms.filter((m) => m.y === out.y).map((m) => m.x)));
    }
  });

  it('kept modules stay where they are and the others flow around them', () => {
    const p = buildSetup(createEmptyPatch(), 'acid', new Rng(9));
    const kept = p.modules.find((m) => m.type === 'clock')!;
    const ms = p.modules.map((m) => (m === kept ? { ...m, x: 700, y: 330 } : m));
    const out = tidy(ms, p.cables, { fixed: new Set([kept.id]) });
    expect(out.find((m) => m.id === kept.id)).toMatchObject({ x: 700, y: 330 });
    expect(overlapping(out)).toBe(false);
  });

  it('tidying a tidy rack changes nothing', () => {
    const p = buildSetup(createEmptyPatch(), 'dub', new Rng(3));
    expect(tidy(p.modules, p.cables)).toEqual(p.modules);
  });

  it('new and copied modules land on the grid in a free place', () => {
    const p = buildSetup(createEmptyPatch(), 'acid', new Rng(4));
    const clock = p.modules.find((m) => m.type === 'clock')!;
    const at = freeSpot(p.modules, 'lfo', clock.x + 5, clock.y + 5);
    expect([at.x % GRID, at.y]).toEqual([0, clock.y]);
    expect(overlapping([...p.modules, { ...clock, id: 'new', type: 'lfo', ...at }])).toBe(false);
    const copies = clearBelow(p.modules, p.modules.slice(0, 4)).map((m, i) => ({ ...m, id: `copy${i}` }));
    expect(overlapping([...p.modules, ...copies])).toBe(false);
  });

  it('every panel has a free place inside it for every control and jack', () => {
    const wrong: string[] = [];
    for (const t of Object.keys(SPECS) as ModuleType[]) {
      const f = faceOf(t);
      const banked = f.banks?.rows.flatMap((r) => r.ids) ?? [];
      const wanted = [...panelParams(t).map((d) => d.id), ...(t === 'clock' ? ['_bpm', '_swing'] : [])].sort();
      expect([...Object.keys(f.controls), ...banked].sort(), t).toEqual(wanted);
      expect(Object.keys(f.jacks).sort(), t).toEqual(SPECS[t].ports.map((p) => p.id).sort());
      // boxes of everything on the panel, labels included
      const boxes: [string, number, number, number, number][] = [];
      for (const [id, c] of Object.entries(f.controls)) {
        const r = c.r ?? (c.k === 'hero' ? 40 : c.k === 'big' ? 31 : 22);
        if (c.k === 'lamp') boxes.push([id, c.x - 29, c.y - 9, c.x + 29, c.y + 9]);
        else if (c.k === 'slider') boxes.push([id, c.x - 20, c.y - 76, c.x + 20, c.y + 66]);
        else if (id === 'cutoff' && f.dark) boxes.push([id, c.x - r - 14, c.y - r - 30, c.x + r + 14, c.y + r + 14]);
        else boxes.push([id, c.x - r, c.y - r, c.x + r, c.y + r + 14]);
      }
      for (const [id, [x, y]] of Object.entries(f.jacks)) boxes.push(f.dark ? [`>${id}`, x - 13, y - 13, x + 13, y + 27] : [`>${id}`, x - 13, f.lines.some((l) => l[3] === id) ? y - 13 : y - 27, x + 13, y + 13]);
      if (f.widget) boxes.push(['widget', f.widget.x, f.widget.y, f.widget.x + f.widget.w, f.widget.y + f.widget.h]);
      if (f.display) boxes.push(['display', 14, 74, f.width - 14, 104]);
      for (const r of f.banks?.rows ?? []) boxes.push([r.ids[0], f.banks!.x, r.y, f.banks!.x + f.banks!.w, r.y + r.h]);
      boxes.forEach((a, i) => {
        if (a[1] < 4 || a[2] < 44 || a[3] > f.width - 4 || a[4] > PANEL_H - 8) wrong.push(`${t}.${a[0]} sticks out ${a.slice(1).map((v) => Math.round(v as number))} of ${f.width}`);
        for (const b of boxes.slice(i + 1)) if (a[1] < b[3] && b[1] < a[3] && a[2] < b[4] && b[2] < a[4]) wrong.push(`${t}: ${a[0]} on ${b[0]}`);
      });
      // the plate holds the outputs and nothing else, and a line crosses no control but its own
      if (f.plate) {
        const [x, y, w, h] = f.plate;
        for (const p of SPECS[t].ports) {
          const j = f.jacks[p.id];
          const on = j[0] > x && j[0] < x + w && j[1] > y && j[1] < y + h;
          if (on !== (p.dir === 'out')) wrong.push(`${t}.${p.id} ${on ? 'on' : 'off'} the plate`);
        }
        if (x < 3 || x + w > f.width - 3) wrong.push(`${t} plate sticks out`);
      }
      for (const [x, y0, y1, port] of f.lines) for (const b of boxes) if (b[0] !== `>${port}` && x > b[1] && x < b[3] && b[2] < y1 && b[4] > y0 + 1) wrong.push(`${t}: line to ${port} crosses ${b[0]}`);
      for (const p of SPECS[t].ports) expect(portOffset(t, p.id)).toEqual({ x: f.jacks[p.id][0], y: f.jacks[p.id][1] });
    }
    expect(wrong.join("\n")).toBe("");
  });
});
