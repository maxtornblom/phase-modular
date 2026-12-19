// What a native UI needs from the store: the engine JSON plus the rack layout to draw (module position, size,
// colour and jacks). Shared by the Qt app's logic bundle and scripts/export-engine-patch.ts.
import { SPECS, portOffset } from '../core/moduleSpecs';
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
    h: panelHeight(m.type) + (m.type === 'lfo' || m.type === 'compressor' ? 16 : 0), // (the meter bar the web layout flows in)
    rack: m.rack ?? 'main',
    locked: m.locked,
    patterned: !!SPECS[m.type].patterned,
    hasPan: SPECS[m.type].params.some((d) => d.id === 'pan'),
    hasStereo: SPECS[m.type].params.some((d) => d.id === 'stereo'),
    variantType: ['drums', 'bass', 'lead', 'pad'].indexOf(m.type) >= 0,
    // widget area above the knobs (drum grid, step strip, ...): same numbers as estimateHeight
    widgetH: m.type === 'drums' || m.type === 'drumseq' ? 92 : SPECS[m.type].patterned ? 44 : m.type === 'pad' ? 28 : m.type === 'lfo' || m.type === 'compressor' ? 16 : 0,
    // (pan knobs and the effects' stereo switch are engine-only until the stereo UI lands: the panel heights do not count them yet)
    params: SPECS[m.type].params.filter((d) => !/^pan\d?$/.test(d.id) && d.id !== 'stereo').map((d) => ({ id: d.id, label: d.label, kind: d.kind, def: d.def, min: d.min, max: d.max, curve: d.curve ?? 'lin', unit: d.unit ?? '', int: !!d.int, options: d.options ?? [] })),
    ports: SPECS[m.type].ports.map((pt) => ({ id: pt.id, label: pt.label, dir: pt.dir, type: pt.type, ...portOffset(m.type, pt.id, pt.dir) })),
  }));
}

/** The engine patch with `layout` (every module), `rackCables` (every cable, resolved or not) `values` (every module's knob values, as stored) and `patterns` (step patterns) attached. */
export function patchView(p: Patch) {
  return { ...toEnginePatch(p), layout: rackLayout(p), rackCables: p.cables, values: Object.fromEntries(p.modules.map((m) => [m.id, m.params])), patterns: Object.fromEntries(p.modules.filter((m) => m.pattern).map((m) => [m.id, m.pattern])) };
}
