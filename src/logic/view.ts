// What a native UI needs from the store: the engine JSON plus the rack layout to draw (module position, size,
// colour and jacks). Shared by the Qt app's logic bundle and scripts/export-engine-patch.ts.
import { SPECS, panelLayout, panelParams, portOffset } from '../core/moduleSpecs';
import { panelHeight } from '../core/patch';
import type { Patch } from '../core/types';
import { toEnginePatch } from '../engine-client/protocol';

export function rackLayout(p: Patch) {
  return p.modules.map((m) => ({
    id: m.id,
    type: m.type,
    label: SPECS[m.type].label,
    color: SPECS[m.type].color,
    x: m.x,
    y: m.y,
    w: SPECS[m.type].width,
    h: panelHeight(m.type),
    cols: panelLayout(m.type).cols,
    jackTop: panelLayout(m.type).jackTop,
    rack: m.rack ?? 'main',
    locked: m.locked,
    patterned: !!SPECS[m.type].patterned,
    hasPan: SPECS[m.type].params.some((d) => d.id === 'pan'),
    hasStereo: SPECS[m.type].params.some((d) => d.id === 'stereo'),
    variantType: ['drums', 'bass', 'lead', 'pad'].indexOf(m.type) >= 0,
    widgetH: panelLayout(m.type).widgetH, // widget area above the knobs (drum grid, step strip, filter curve, meter)
    params: panelParams(m.type).map((d) => ({ id: d.id, label: d.label, kind: d.kind, def: d.def, min: d.min, max: d.max, curve: d.curve ?? 'lin', unit: d.unit ?? '', int: !!d.int, options: d.options ?? [] })),
    ports: SPECS[m.type].ports.map((pt) => ({ id: pt.id, label: pt.label, dir: pt.dir, type: pt.type, ...portOffset(m.type, pt.id, pt.dir) })),
  }));
}

/** The engine patch with `layout` (every module), `rackCables` (every cable, resolved or not) `values` (every module's knob values, as stored) and `patterns` (step patterns) attached. */
export function patchView(p: Patch) {
  return { ...toEnginePatch(p), layout: rackLayout(p), rackCables: p.cables, values: Object.fromEntries(p.modules.map((m) => [m.id, m.params])), patterns: Object.fromEntries(p.modules.filter((m) => m.pattern).map((m) => [m.id, m.pattern])) };
}
