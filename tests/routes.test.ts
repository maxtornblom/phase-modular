import { describe, expect, it } from 'vitest';
// @ts-expect-error plain JavaScript shared with the QML rack
import { cableColor, distanceTo, routeCables } from '../native/app/routes.mjs';
import { factoryPatch } from '../src/state/actions';
import { SPECS, portOffset } from '../src/core/moduleSpecs';
import { PANEL_H } from '../src/core/faces';

type Pt = [number, number];
type Route = { points: Pt[]; path: string; mid: Pt };
const p = factoryPatch('melodic');
const modules = p.modules.map((m) => ({ id: m.id, x: m.x, y: m.y, w: SPECS[m.type].width, h: PANEL_H }));
const jack = (r: { module: string; port: string }) => {
  const m = p.modules.find((x) => x.id === r.module)!;
  const o = portOffset(m.type, r.port);
  return { m: m.id, x: m.x + o.x, y: m.y + o.y };
};
const cables = p.cables.map((c) => ({ id: c.id, a: jack(c.from), b: jack(c.to) }));
const routes = routeCables(modules, cables) as Record<string, Route>;

describe('tidy cables', () => {
  it('every cable runs from its one jack to its other, in straight stretches', () => {
    for (const c of cables) {
      const { points } = routes[c.id];
      expect(points[0]).toEqual([c.a.x, c.a.y]);
      expect(points[points.length - 1]).toEqual([c.b.x, c.b.y]);
      for (let i = 1; i < points.length; i++) expect(points[i][0] === points[i - 1][0] || points[i][1] === points[i - 1][1]).toBe(true);
    }
  });
  it('the long stretches keep off the panels', () => {
    for (const c of cables)
      for (let i = 1; i < routes[c.id].points.length; i++) {
        const [a, b] = [routes[c.id].points[i - 1], routes[c.id].points[i]];
        if (a[1] !== b[1] || a[0] === b[0]) continue;
        for (const m of modules) expect(a[1] > m.y && a[1] < m.y + m.h && Math.max(a[0], b[0]) > m.x && Math.min(a[0], b[0]) < m.x + m.w).toBe(false);
      }
  });
  it('two cables do not lie on top of each other while there are lanes', () => {
    const many = Array.from({ length: 10 }, (_, i) => ({ id: `c${i}`, a: { m: 'a', x: 10 + i, y: 480 }, b: { m: 'b', x: 400 + i, y: 480 } }));
    const r = routeCables([{ id: 'a', x: 0, y: 0, w: 200, h: 504 }, { id: 'b', x: 300, y: 0, w: 200, h: 504 }], many) as Record<string, Route>;
    expect(new Set(many.map((c) => r[c.id].points[1][1])).size).toBe(10);
  });
  it('the middle lies on the cable, and distances are measured to it', () => {
    for (const c of cables) expect(distanceTo(routes[c.id].points, ...routes[c.id].mid)).toBeLessThan(0.01);
    expect(distanceTo([[0, 0], [10, 0]], 5, 4)).toBe(4);
  });
  it('a cable keeps its colour', () => {
    expect(cableColor('c12')).toBe(cableColor('c12'));
    expect(new Set(cables.map((c) => cableColor(c.id))).size).toBeGreaterThan(4);
  });
});
