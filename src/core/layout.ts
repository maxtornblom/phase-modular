// Where modules go on the canvas: like a modular rack, in rows of one panel height. The clock and the sequencers sit in
// the top row, then every voice with its effects beside it in the order the sound runs, the output last. The gap under a
// row is left to the cables.
import { PANEL_H, SPECS } from './moduleSpecs';
import type { Cable, ModuleState, ModuleType } from './types';

export const GRID = 24;
export const ROW_GAP = 72;
export const ROW_PITCH = PANEL_H + ROW_GAP;
const LEFT = 48;
const TOP = 48;
/** Width over height a rack aims for: about the canvas next to an open side bar. */
const ASPECT = 1.9;

export const snap = (v: number) => Math.round(v / GRID) * GRID;

/** Voices from the bottom of the mix to the top; anything not listed comes after. */
const VOICES: ModuleType[] = ['kick', 'deepkick', 'hardkick', 'snare', 'asnare', 'clap', 'aclap', 'hat', 'metal', 'perc', 'fmdrum', 'perc4', 'twindrum', 'fracture', 'drums', 'bass', 'acid', 'lead', 'vco', 'osc', 'resonator', 'pad', 'drone', 'noise'];

const widthOf = (m: ModuleState) => SPECS[m.type].width;
const hasPort = (t: ModuleType, dir: 'in' | 'out', type: string) => SPECS[t].ports.some((p) => p.dir === dir && p.type === type);

/** The modules in groups that belong side by side: [clock + sequencers, one chain per voice ..., output]. */
function groups(modules: ModuleState[], cables: Cable[]): { control: ModuleState[]; chains: ModuleState[][] } {
  const byId = new Map(modules.map((m) => [m.id, m]));
  const wires = cables.filter((c) => byId.has(c.from.module) && byId.has(c.to.module) && c.from.module !== c.to.module);
  const to = (m: ModuleState) => wires.filter((c) => c.from.module === m.id).map((c) => byId.get(c.to.module)!);
  const from = (m: ModuleState) => wires.filter((c) => c.to.module === m.id).map((c) => byId.get(c.from.module)!);
  const isOut = (m: ModuleState) => m.type === 'output' || m.type === 'masterout';
  const makesSound = (m: ModuleState) => hasPort(m.type, 'out', 'audio');
  const rank = (m: ModuleState) => (VOICES.indexOf(m.type) + VOICES.length + 1) % (VOICES.length + 1);

  const placed = new Set<string>();
  const chains: ModuleState[][] = [];
  const follow = (m: ModuleState, chain: ModuleState[]) => {
    if (placed.has(m.id) || isOut(m)) return;
    // where several voices meet (a mixer, a shared reverb) the module waits for the last of them
    if (chain.length && from(m).some((s) => makesSound(s) && !placed.has(s.id))) return;
    placed.add(m.id);
    // what only shapes this module (an LFO, an envelope) stands in front of it
    for (const s of from(m)) if (!placed.has(s.id) && !makesSound(s) && !hasPort(s.type, 'in', 'clock') && s.type !== 'clock' && to(s).every((t) => t === m || placed.has(t.id))) { placed.add(s.id); chain.push(s); }
    chain.push(m);
    for (const t of to(m)) if (makesSound(t)) follow(t, chain);
  };
  const sources = modules.filter((m) => makesSound(m) && !from(m).some(makesSound));
  for (const m of [...sources].sort((a, b) => rank(a) - rank(b))) {
    const chain: ModuleState[] = [];
    follow(m, chain);
    if (chain.length) chains.push(chain);
  }
  for (const m of modules) if (makesSound(m) && !placed.has(m.id)) { placed.add(m.id); chains.push([m]); } // (feedback loops)

  // sequencers in the order of the voices they play, so their cables run down instead of across
  const order = new Map(chains.flat().map((m, i) => [m.id, i]));
  const reach = (m: ModuleState) => Math.min(1e6, ...to(m).map((t) => order.get(t.id) ?? 1e6));
  const control = modules.filter((m) => !placed.has(m.id) && !isOut(m)).sort((a, b) => (a.type === 'clock' ? -1 : b.type === 'clock' ? 1 : reach(a) - reach(b)));
  const outs = modules.filter(isOut);
  if (outs.length) chains.push(outs);
  return { control, chains };
}

/** New places for the modules of one rack (id -> x, y). `fixed` modules stay where they are and the others flow around them. */
export function tidyPlaces(modules: ModuleState[], cables: Cable[], fixed: ReadonlySet<string> = new Set()): Map<string, { x: number; y: number }> {
  const walls = modules.filter((m) => fixed.has(m.id));
  const { control, chains } = groups(modules, cables);
  const free = (list: ModuleState[]) => list.filter((m) => !fixed.has(m.id));
  const blocks = [free(control), ...chains.map(free)].filter((b) => b.length);
  const total = modules.reduce((n, m) => n + widthOf(m) + GRID, 0);
  const widest = Math.max(...modules.map(widthOf));

  const flow = (limit: number) => {
    const at = new Map<string, { x: number; y: number }>();
    const ends: number[] = []; // where each row stops
    let x = LEFT;
    let row = 0;
    const put = (m: ModuleState) => {
      const w = widthOf(m);
      for (let guard = 0; guard < 1000; guard++) {
        const y = TOP + row * ROW_PITCH;
        if (x > LEFT && x + w > LEFT + limit) { x = LEFT; row++; continue; }
        const wall = walls.find((o) => x < o.x + widthOf(o) + GRID && o.x < x + w + GRID && y < o.y + ROW_PITCH && o.y < y + ROW_PITCH);
        if (!wall) break;
        x = snap(wall.x + widthOf(wall) + GRID + GRID / 2 - 1);
      }
      at.set(m.id, { x, y: TOP + row * ROW_PITCH });
      ends[row] = x + w - LEFT;
      x += w + GRID;
    };
    blocks.forEach((block, i) => {
      const w = block.reduce((n, m) => n + widthOf(m) + GRID, -GRID);
      const left = limit - (x - LEFT);
      // a chain starts a new row rather than being cut in two, unless that would leave a big hole
      if (i > 0 && x > LEFT && w > left && w <= limit && left < limit * 0.3) { x = LEFT; row++; }
      block.forEach(put);
      if (i === 0 && control.length > 1 && x - LEFT > limit * 0.6) { x = LEFT; row++; } // the voices start under the sequencers
    });
    return { at, rows: ends.length, ragged: ends.slice(0, -1).reduce((n, e) => n + Math.max(0, Math.max(...ends) - e), 0), width: Math.max(...ends), last: ends[ends.length - 1] };
  };

  // try the widths around the wanted shape and take the one with the straightest right edge
  const wanted = Math.sqrt(total * ROW_PITCH * ASPECT);
  let best: ReturnType<typeof flow> | undefined;
  let bestCost = Infinity;
  for (let f = 0.7; f <= 1.7; f += 0.05) {
    const r = flow(Math.max(widest, wanted * f));
    const shape = Math.abs(Math.log(r.width / (r.rows * ROW_PITCH) / ASPECT));
    const stub = r.rows > 1 ? Math.max(0, 0.5 - r.last / r.width) * r.width * 1.5 : 0; // a last row with next to nothing in it
    const cost = shape * wanted * 0.6 + r.ragged / Math.max(1, r.rows - 1) + stub;
    if (cost < bestCost - 1e-6) { best = r; bestCost = cost; }
  }
  return best!.at;
}

/** The modules with every rack laid out in rows. */
export function tidy(modules: ModuleState[], cables: Cable[], opts: { rack?: string; fixed?: ReadonlySet<string> } = {}): ModuleState[] {
  const rackOf = (m: ModuleState) => m.rack ?? 'main';
  const at = new Map<string, { x: number; y: number }>();
  for (const rack of new Set(modules.map(rackOf))) {
    if (opts.rack !== undefined && rack !== opts.rack) continue;
    const mine = modules.filter((m) => rackOf(m) === rack);
    if (mine.some((m) => !opts.fixed?.has(m.id))) for (const [id, p] of tidyPlaces(mine, cables, opts.fixed)) at.set(id, p);
  }
  return modules.map((m) => (at.has(m.id) ? { ...m, ...at.get(m.id)! } : m));
}

/** Where a new module goes: at x, y on the grid, or if that is taken the first free place to the right of it. */
export function freeSpot(modules: ModuleState[], type: ModuleType, x: number, y: number, rack = 'main'): { x: number; y: number } {
  const at = { x: snap(x), y: snap(y) };
  const mine = modules.filter((m) => (m.rack ?? 'main') === rack);
  for (;;) {
    const hit = mine.find((o) => at.x < o.x + widthOf(o) && o.x < at.x + SPECS[type].width && at.y < o.y + PANEL_H && o.y < at.y + PANEL_H);
    if (!hit) return at;
    at.x = Math.ceil((hit.x + widthOf(hit)) / GRID) * GRID + GRID;
  }
}

/** Moves a group of new modules down, a row at a time, until it covers nothing. */
export function clearBelow(modules: ModuleState[], group: ModuleState[]): ModuleState[] {
  let out = group.map((m) => ({ ...m, y: m.y + ROW_PITCH }));
  while (out.some((m) => modules.some((o) => overlapping([o, m])))) out = out.map((m) => ({ ...m, y: m.y + ROW_PITCH }));
  return out;
}

/** Do any two panels of a rack overlap? (racks saved when the panels were smaller) */
export function overlapping(modules: ModuleState[]): boolean {
  return modules.some((a, i) => modules.some((b, j) => j > i && (a.rack ?? 'main') === (b.rack ?? 'main') && a.x < b.x + widthOf(b) && b.x < a.x + widthOf(a) && a.y < b.y + PANEL_H && b.y < a.y + PANEL_H));
}
