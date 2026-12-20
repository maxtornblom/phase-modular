// Movement for a generated rack, so it does not sit on one bar forever:
//  - addMotion: slow LFOs (4 or 8 bars a cycle) on the filter cutoffs of the melodic parts, so the sound opens and
//    closes over a phrase instead of standing still;
//  - arrangeSong: a looping song of sections (groove, full, break, drop, strip ...) that drop parts out and bring them
//    back, sized per genre. It starts with the groove playing, so Randomize + Play is never an empty intro.
// Both draw from their own forked Rng (buildSetup), so the rack itself is the one the generator built.
import { createModule, estimateHeight, newId } from '../patch';
import { Rng } from '../rng';
import { createSongPart, songRole, songTracks } from '../song';
import { generateArpGrid } from './params';
import type { Genre } from '../genres';
import type { Cable, ModuleState, ModuleType, Patch, Song } from '../types';

/** How likely each melodic part gets its own slow cutoff LFO, per genre family (default 0.55). */
const MOTION: Record<string, number> = {
  ambient: 0.9, dub: 0.8, melodic: 0.75, trance: 0.7, proghouse: 0.7, deephouse: 0.65, minimal: 0.65, detroit: 0.6, acid: 0.7,
  industrial: 0.45, ebm: 0.45, chaos: 0.6, berlin: 0.55,
};
const CUT_TARGETS: ModuleType[] = ['bass', 'acid', 'lead', 'pad', 'lowpass', 'highpass', 'drone', 'noise'];

export function addMotion(p: Patch, g: Genre, rng: Rng): Patch {
  const chance = MOTION[g.family ?? g.id] ?? 0.55;
  const fed = new Set(p.cables.filter((c) => c.to.port === 'cut').map((c) => c.to.module));
  const modules = [...p.modules];
  const cables: Cable[] = [...p.cables];
  // the new LFOs stack in the control column under whatever is there
  let y = Math.max(40, ...modules.filter((m) => m.x < 200 && m.rack !== 'master').map((m) => m.y + estimateHeight(m.type) + 30));
  for (const t of p.modules) {
    if (t.rack === 'master' || t.locked || !CUT_TARGETS.includes(t.type) || fed.has(t.id)) continue;
    if (!rng.chance(chance)) continue;
    const lfo: ModuleState = {
      ...createModule('lfo', 40, y),
      params: {
        shape: rng.pick(['sine', 'sine', 'triangle', 'sawtooth', 'random']),
        rate: rng.pick(['16', '32', '32']), // a cycle every 4 or 8 bars
        depth: Math.round(rng.range(t.type === 'pad' || t.type === 'drone' ? 0.25 : 0.15, t.type === 'bass' || t.type === 'acid' ? 0.35 : 0.5) * 100) / 100,
      },
    };
    if (t.rack) lfo.rack = t.rack;
    y += estimateHeight('lfo') + 30;
    modules.push(lfo);
    cables.push({ id: newId('c'), from: { module: lfo.id, port: 'out' }, to: { module: t.id, port: 'cut' } });
  }
  return { ...p, modules, cables };
}

type Section = { name: string; bars: number; plays: ModuleType[] };

/** Section plans per family; every one opens with the groove (drums + bass) and loops. */
function plan(g: Genre, rng: Rng): Section[] {
  const fam = g.family ?? g.id;
  const all: ModuleType[] = ['drums', 'bass', 'lead', 'pad'];
  if (fam === 'ambient')
    return [
      { name: 'Bed', bars: 8, plays: ['pad', 'bass'] },
      { name: 'Bloom', bars: 8, plays: all },
      { name: 'Air', bars: 4, plays: ['pad', 'lead'] },
      { name: 'Bloom 2', bars: 8, plays: all },
    ];
  if (fam === 'dub')
    return [
      { name: 'Riddim', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 8, plays: all },
      { name: 'Dub', bars: 4, plays: rng.chance(0.5) ? ['drums', 'pad'] : ['bass', 'pad'] },
      { name: 'Full 2', bars: 8, plays: all },
      { name: 'Drop', bars: 4, plays: ['drums'] },
    ];
  const breakPlays: ModuleType[] = rng.pick([['pad', 'lead'], ['pad', 'lead', 'bass'], ['drums', 'pad']] as ModuleType[][]);
  const strip: ModuleType[] = rng.pick([['drums', 'bass'], ['drums', 'bass', 'pad'], ['drums']] as ModuleType[][]);
  const long = fam === 'trance' || fam === 'proghouse' || fam === 'melodic' ? 16 : 8;
  return [
    { name: 'Groove', bars: 8, plays: ['drums', 'bass', 'pad'] },
    { name: 'Full', bars: long, plays: all },
    { name: 'Break', bars: rng.pick([4, 8]), plays: breakPlays },
    { name: 'Drop', bars: long, plays: all },
    { name: 'Strip', bars: 4, plays: strip },
  ];
}

export function arrangeSong(p: Patch, g: Genre, rng: Rng): Song {
  const tracks = songTracks(p).filter((m) => m.rack !== 'master');
  if (tracks.length < 2) return { enabled: false, parts: [] }; // one part: nothing to arrange
  const present = new Set(tracks.map((m) => songRole(m.type)));
  const parts = plan(g, rng).map((s) => {
    let plays = new Set(s.plays.filter((t) => present.has(t)));
    // a section must play something, and something other than the lead alone
    if (![...plays].some((t) => t !== 'lead')) plays = new Set([...present].filter((t) => t !== 'lead' && t !== 'drums'));
    if (!plays.size) plays = new Set([...present].filter((t) => t !== 'lead'));
    // a thin rack (drums + bass): its breaks still thin out, the drums or the bass rest
    const thinning = s.bars <= 4 || /Break|Air|Dub/.test(s.name);
    if (thinning && plays.size === present.size && present.size >= 2) plays.delete(s.name === 'Break' || s.name === 'Dub' ? 'drums' : 'bass');
    return createSongPart(s.name, s.bars, tracks.filter((m) => !plays.has(songRole(m.type))).map((m) => m.id));
  });
  // a section the same as the one before (a rack without lead / pad) just lengthens it
  const out: typeof parts = [];
  for (const part of parts) {
    const last = out[out.length - 1];
    if (last && last.muted.join() === part.muted.join()) last.bars += part.bars;
    else out.push(part);
  }
  return { enabled: out.some((pt) => pt.muted.length > 0), parts: out };
}

/** Which extra layers a genre family takes, and how often. */
const LAYERS: Record<string, { poly?: number; pluck?: number; air?: number }> = {
  minimal: { poly: 0.5, air: 0.3 }, detroit: { poly: 0.4, pluck: 0.3 }, berlin: { poly: 0.5, air: 0.3 }, industrial: { poly: 0.45 },
  dub: { poly: 0.35, air: 0.5 }, deephouse: { poly: 0.35, pluck: 0.45 }, ukg: { poly: 0.4 }, electro: { poly: 0.4 },
  melodic: { pluck: 0.55, air: 0.3 }, proghouse: { pluck: 0.5 }, trance: { pluck: 0.5 }, ambient: { pluck: 0.4, air: 0.6 },
  synthpop: { pluck: 0.4 }, italo: { pluck: 0.4 }, acid: { poly: 0.3 },
};

/**
 * Extra layers built from the modular modules, each on its own row under the rack and quiet in the mix:
 *  - poly: a Euclid rhythm (odd lengths, so it drifts against the 4/4) playing Perc 4 voices, panned;
 *  - pluck: a Chord Arp on the patch's chords playing a VCO through a low pass gate and a stereo delay;
 *  - air: pink noise through a slowly sweeping Sieve, panned.
 */
export function addLayers(p: Patch, g: Genre, rng: Rng): Patch {
  const want = LAYERS[g.family ?? g.id] ?? {};
  const mod = [...p.modules];
  const cables: Cable[] = [...p.cables];
  const clock = mod.find((m) => m.type === 'clock' && m.rack !== 'master');
  const out = mod.find((m) => m.type === 'output' && m.rack !== 'master');
  if (!clock || !out) return p;
  let y = Math.max(...mod.filter((m) => m.rack !== 'master').map((m) => m.y + estimateHeight(m.type))) + 60;
  const add = (type: ModuleType, x: number, params: Record<string, number | string | boolean>) => {
    const m: ModuleState = { ...createModule(type, x, y), params: { ...createModule(type, 0, 0).params, ...params } };
    mod.push(m);
    return m;
  };
  const wire = (a: ModuleState, ap: string, b: ModuleState, bp: string) => cables.push({ id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 100) / 100;
  const rowH = (types: ModuleType[]) => Math.max(...types.map((t) => estimateHeight(t))) + 50;
  const draws = { poly: rng.next(), pluck: rng.next(), air: rng.next() }; // (one draw each, so a layer's own choices never shift the others)
  if (want.poly && draws.poly < want.poly) {
    const steps = rng.pick([5, 7, 9, 11, 13]);
    const eu = add('euclid', 250, { steps, pulses: Math.max(2, Math.round(steps * R(0.35, 0.55))), rotate: rng.int(0, steps - 1), prob: R(0.75, 1) });
    const pc = add('perc4', 620, { tune: R(140, 520), pspread: R(0.3, 0.8), fm: R(0.2, 0.6), decay: R(0.15, 0.4), noise: R(0.1, 0.4), vari: rng.int(0, 7), level: R(0.3, 0.42), pan: R(-0.45, 0.45) });
    wire(clock, 's16', eu, 'clk');
    wire(eu, 'hit', pc, rng.pick(['trig2', 'trig3']));
    if (rng.chance(0.4)) wire(eu, 'inv', pc, 'trig4');
    wire(pc, 'out', out, 'in');
    y += rowH(['euclid', 'perc4']);
  }
  if (want.pluck && draws.pluck < want.pluck) {
    const arp = add('chordarp', 250, { arpLen: rng.pick([8, 16]), chordType: rng.pick(['triad', 'seventh', 'sus']), every: rng.pick([1, 2]), oct: rng.pick([0, 1]), gate: R(0.2, 0.45) });
    arp.pattern = generateArpGrid(rng);
    const vco = add('vco', 620, { wave: rng.pick(['saw', 'square', 'triangle']), level: R(0.4, 0.55), glide: 0 });
    const lpg = add('lpg', 960, { resp: R(0.25, 0.6), offset: 0, mode: 'both' });
    const dly = add('delay', 1190, { time: rng.pick(['0.75', '1.5']), feedback: R(0.35, 0.55), tone: R(2500, 6000), mix: R(0.3, 0.45), stereo: 'stereo', pingpong: true });
    wire(clock, rng.pick(['s8', 's16']), arp, 'clk');
    wire(arp, 'cv', vco, 'note');
    wire(arp, 'gate', lpg, 'trig');
    wire(vco, 'out', lpg, 'in');
    wire(lpg, 'out', dly, 'in');
    wire(dly, 'out', out, 'in');
    y += rowH(['chordarp', 'vco', 'lpg', 'delay']);
  }
  if (want.air && draws.air < want.air) {
    const nz = add('noise', 250, { colour: 'pink', level: R(0.18, 0.28), pan: R(-0.3, 0.3) });
    const sv = add('sieve', 620, { freq: R(300, 1200), spacing: R(0.35, 0.65), count: rng.int(4, 8), mode: rng.pick(['peak', 'notch']), rate: R(0.03, 0.12), ssweep: R(0.3, 0.7), spread: R(0.3, 0.8), mix: 1 });
    wire(nz, 'out', sv, 'in');
    wire(sv, 'out', out, 'in');
    y += rowH(['noise', 'sieve']);
  }
  return { ...p, modules: mod, cables };
}
