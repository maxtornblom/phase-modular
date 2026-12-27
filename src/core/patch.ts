// Patch construction, ids, validation and (de)serialization.
import { REST, hasRest, soundingTracks } from './audible';
import { cleanChannel, cleanFx, mixerWith } from './channels';
import { PANEL_H, SPECS, defaultParams } from './moduleSpecs';
import { SONG_TRACK_TYPES, defaultSong, normalizeSong } from './song';
import { cleanOrder } from './trackOrder';
import type { Cable, ModuleState, ModuleType, Patch, Rack, RackNote, Variant } from './types';

let counter = 0;
export function newId(prefix: string): string {
  counter = (counter + 1) % 1e6;
  return `${prefix}-${Date.now().toString(36).slice(-4)}${Math.floor(Math.random() * 1e6).toString(36)}${counter.toString(36)}`;
}

export function createModule(type: ModuleType, x: number, y: number): ModuleState {
  return { id: newId(type), type, x, y, params: defaultParams(type), locked: false };
}

export function createEmptyPatch(): Patch {
  return {
    version: 1,
    song: defaultSong(),
    bpm: 128,
    swing: 0.1,
    groove: 0.15,
    key: 9,
    scale: 'minor',
    genre: 'minimal',
    harmony: { progression: [0, 0, 5, 3], barsPerChord: 2, locked: false },
    master: { volume: 0.8, lowcut: 25, highcut: 18000, drive: 0.1, glue: 0.4 },
    modules: [createModule('output', 1420, 300)],
    cables: [],
    view: { x: 40, y: 20, zoom: 0.8 },
  };
}

export function cableKey(c: Cable): string {
  return `${c.from.module}:${c.from.port}>${c.to.module}:${c.to.port}`;
}

/** The height a module's panel is drawn at: every panel is one rack row tall. */
export function estimateHeight(_type: ModuleType): number {
  return PANEL_H;
}

/** Moves modules down until no two panels of a rack overlap (racks saved with shorter panels, before the jack bay
 *  moved into the panel). Modules that do not overlap anything keep their place. */
export function unstack(modules: ModuleState[]): void {
  const gap = 12;
  const order = [...modules].sort((a, b) => a.y - b.y || a.x - b.x);
  const placed: ModuleState[] = [];
  for (const m of order) {
    const w = SPECS[m.type].width;
    for (let guard = 0; guard < 200; guard++) {
      const hit = placed.find((o) => (o.rack ?? 'main') === (m.rack ?? 'main') && m.x < o.x + SPECS[o.type].width && o.x < m.x + w && m.y < o.y + estimateHeight(o.type) + gap && o.y < m.y + estimateHeight(m.type));
      if (!hit) break;
      m.y = hit.y + estimateHeight(hit.type) + gap;
    }
    placed.push(m);
  }
}

const isObj = (v: unknown): v is Record<string, unknown> => typeof v === 'object' && v !== null;

/** The slowest and the fastest tempo: what the styles use. The same range is on the tempo in the top bar and on the Clock. */
export const BPM = [60, 200] as const;

/** Modules of a rack that is gone join the first rack, under what is there; an output of theirs gives way to the one of that rack. Changes
 *  `modules`; hands back which output stands for which. */
function takeIn(modules: ModuleState[], lost: ReadonlySet<ModuleState>): Map<string, string> {
  const outputs = new Map<string, string>();
  if (!lost.size) return outputs;
  const own = modules.filter((m) => !m.rack && !lost.has(m));
  const out = own.find((m) => m.type === 'output') ?? [...lost].find((m) => m.type === 'output');
  const others = own.filter((m) => m.type !== 'output');
  const news = [...lost].filter((m) => m.type !== 'output');
  if (others.length && news.length) {
    const down = Math.max(...others.map((m) => m.y + estimateHeight(m.type))) + 60 - Math.min(...news.map((m) => m.y));
    for (const m of news) m.y += down;
  }
  for (const m of lost)
    if (out && m.type === 'output' && m !== out) {
      outputs.set(m.id, out.id);
      modules.splice(modules.indexOf(m), 1);
    }
  return outputs;
}

/** Validate and normalize a loaded patch. Throws on structurally invalid data. */
export function parsePatch(json: string): Patch {
  const raw = JSON.parse(json) as unknown;
  if (!isObj(raw) || raw.version !== 1 || !Array.isArray(raw.modules) || !Array.isArray(raw.cables)) {
    throw new Error('Not a PHASE patch file');
  }
  const base = createEmptyPatch();
  const modules: ModuleState[] = [];
  const racks = parseRacks(raw.racks);
  const rackIds = new Set(['main', 'master', ...racks.map((r) => r.id)]);
  const lost = new Set<ModuleState>(); // of a rack that is gone (earlier versions could go on building in one)
  for (const m of raw.modules as unknown[]) {
    if (!isObj(m) || typeof m.id !== 'string' || !(String(m.type) in SPECS)) continue;
    const type = m.type as ModuleType;
    const gone = m.rack !== undefined && m.rack !== '' && !rackIds.has(String(m.rack));
    const made: ModuleState = {
      id: m.id,
      type,
      x: Number(m.x) || 0,
      y: Number(m.y) || 0,
      params: { ...defaultParams(type), ...(isObj(m.params) ? (m.params as ModuleState['params']) : {}) },
      pattern: isObj(m.pattern) ? (m.pattern as unknown as ModuleState['pattern']) : undefined,
      locked: !!m.locked,
      ...(!gone && typeof m.rack === 'string' && m.rack !== '' && m.rack !== 'main' ? { rack: m.rack } : {}),
      ...parseVariants(m.variants),
    };
    modules.push(made);
    if (gone) lost.add(made);
  }
  const outputs = takeIn(modules, lost);
  if (!modules.some((m) => m.type === 'output' && !m.rack)) modules.push(base.modules[0]);
  for (const r of racks) if (!modules.some((m) => m.type === 'output' && m.rack === r.id)) modules.push({ ...createModule('output', 1420, 300), rack: r.id });
  const ids = new Set(modules.map((m) => m.id));
  for (const r of racks) ids.add(`rack:${r.id}`);
  ids.add('rack:main');
  // (off and solo find cables by their ids: every one needs its own)
  const taken = new Set<string>();
  const cables = (raw.cables as Cable[])
    .map((c) => (isObj(c) && outputs.has(c.to?.module) ? { ...c, to: { ...c.to, module: outputs.get(c.to.module)! } } : c))
    .filter((c) => isObj(c) && ids.has(c.from?.module) && ids.has(c.to?.module))
    .map((c) => {
      const own = typeof c.id === 'string' && c.id !== '' && !taken.has(c.id) ? c : { ...c, id: newId('c') };
      taken.add(own.id);
      return own;
    });
  const p = raw as Partial<Patch>;
  return {
    ...base,
    bpm: clampNum(p.bpm, BPM[0], BPM[1], base.bpm),
    swing: clampNum(p.swing, 0, 1, base.swing),
    groove: clampNum(p.groove, 0, 1, base.groove),
    key: clampNum(p.key, 0, 11, base.key),
    scale: typeof p.scale === 'string' ? p.scale : base.scale,
    genre: typeof p.genre === 'string' ? p.genre : base.genre,
    harmony: isObj(p.harmony) && Array.isArray(p.harmony.progression) && p.harmony.progression.length ? { ...base.harmony, ...p.harmony } : base.harmony,
    master: { ...base.master, ...(isObj(p.master) ? p.master : {}) },
    view: { ...base.view, ...(isObj(p.view) ? p.view : {}) },
    modules,
    cables,
    ...(racks.length ? { racks } : {}),
    ...(typeof raw.firstRack === 'string' && raw.firstRack.trim() ? { firstRack: raw.firstRack.trim().slice(0, 40) } : {}),
    ...cleanOrder(raw.trackOrder, new Set(modules.map((m) => m.id))),
    ...parseNotes(p.notes, rackIds),
    song: normalizeSong(p.song, ids, new Map(modules.map((m) => [m.id, m.type]))),
    ...parseMixer(p.mixer, ids, { modules, cables }),
  };
}

function parseNotes(raw: unknown, rackIds: ReadonlySet<string>): { notes: RackNote[] } | Record<string, never> {
  if (!Array.isArray(raw)) return {};
  const notes = raw
    .filter((n): n is RackNote => isObj(n) && typeof n.id === 'string' && n.id !== '' && Number.isFinite(Number(n.x)) && Number.isFinite(Number(n.y)))
    .map((n) => ({ id: n.id, x: Math.round(Number(n.x)), y: Math.round(Number(n.y)), text: typeof n.text === 'string' ? n.text.slice(0, 500) : '', ...(typeof n.rack === 'string' && n.rack && rackIds.has(n.rack) ? { rack: n.rack } : {}) }));
  return notes.length ? { notes } : {};
}

function parseRacks(raw: unknown): Rack[] {
  if (!Array.isArray(raw)) return [];
  return raw.filter((r): r is Rack => isObj(r) && typeof r.id === 'string' && r.id !== '' && r.id !== 'main' && r.id !== 'master').map((r) => ({ id: r.id, name: typeof r.name === 'string' && r.name.trim() ? r.name.slice(0, 40) : 'Rack' }));
}

const isDevelopment = (d: unknown): d is NonNullable<Variant['from']> => isObj(d) && ['lift', 'strip', 'answer', 'fill'].includes(String(d.how)) && typeof d.seed === 'number' && Number.isFinite(d.seed);

function parseVariants(raw: unknown): { variants: Variant[] } | Record<string, never> {
  if (!Array.isArray(raw)) return {};
  const variants = raw.filter((v): v is Variant => isObj(v) && typeof v.id === 'string' && v.id !== '' && isObj(v.params)).map((v) => ({ id: v.id, name: typeof v.name === 'string' ? v.name : 'Var', params: { ...v.params }, ...(isObj(v.pattern) ? { pattern: v.pattern } : {}), ...(isDevelopment(v.from) ? { from: { how: v.from.how, seed: v.from.seed } } : {}) }));
  return variants.length ? { variants } : {};
}

function parseMixer(raw: unknown, ids: Set<string>, p: Pick<Patch, 'modules' | 'cables'>): { mixer: NonNullable<Patch['mixer']> } | Record<string, never> {
  if (!isObj(raw)) return {};
  const list = (v: unknown) => (Array.isArray(v) ? v.filter((x): x is string => typeof x === 'string' && (ids.has(x) || x === REST)) : []);
  // (also of a part that is unplugged just now: it gets its strip back with its cable)
  const strips = new Set<string>([...p.modules.filter((m) => SONG_TRACK_TYPES.includes(m.type)).map((m) => m.id), REST, ...[...ids].filter((id) => id.startsWith('rack:'))]);
  const channels = Object.entries(isObj(raw.channels) ? raw.channels : {}).flatMap(([id, c]) => (strips.has(id) && Object.keys(cleanChannel(c)).length ? [[id, cleanChannel(c)]] : []));
  const heard = new Set<string>([...soundingTracks(p).map((m) => m.id), ...(hasRest(p) ? [REST] : []), ...[...ids].filter((id) => id.startsWith('rack:'))]);
  const mixer = mixerWith(undefined, { off: list(raw.off), solo: list(raw.solo).filter((id) => heard.has(id)), channels: Object.fromEntries(channels), fx: cleanFx(raw.fx) });
  return mixer.off.length || mixer.solo.length || mixer.channels || mixer.fx ? { mixer } : {};
}

function clampNum(v: unknown, lo: number, hi: number, def: number): number {
  const n = Number(v);
  return Number.isFinite(n) ? Math.min(hi, Math.max(lo, n)) : def;
}

export function serializePatch(p: Patch): string {
  return JSON.stringify(p, null, 1);
}
