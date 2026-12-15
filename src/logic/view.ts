// What a native UI needs from the store: the engine JSON plus the rack layout to draw (module position, size,
// colour and jacks). Shared by the Qt app's logic bundle and scripts/export-engine-patch.ts.
import { SPECS, portOffset } from '../core/moduleSpecs';
import { estimateHeight } from '../core/patch';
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
    h: estimateHeight(m.type),
    rack: m.rack ?? 'main',
    ports: SPECS[m.type].ports.map((pt) => ({ id: pt.id, label: pt.label, dir: pt.dir, type: pt.type, ...portOffset(m.type, pt.id, pt.dir) })),
  }));
}

/** The engine patch with `layout` (every module) and `rackCables` (every cable, resolved or not) attached. */
export function patchView(p: Patch) {
  return { ...toEnginePatch(p), layout: rackLayout(p), rackCables: p.cables };
}
