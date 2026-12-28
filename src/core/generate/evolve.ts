// Movement for a generated rack, so it does not sit on one bar forever:
//  - addMotion: slow LFOs (4 or 8 bars a cycle) on the filter cutoffs of the melodic parts, so the sound opens and
//    closes over a phrase instead of standing still (one shared modulator in the styles of movement.ts);
//  - arrangeSong: a looping song of sections (groove, full, break, drop, strip ...) that drop parts out and bring them
//    back, sized per genre. It starts with the groove playing, so Randomize + Play is never an empty intro.
// Both draw from their own forked Rng (buildSetup), so the rack itself is the one the generator built.
import { airOf } from './voices';
import { isEasyDnb } from './characters';
import { createModule, estimateHeight, newId } from '../patch';
import { Rng } from '../rng';
import { alongside, deskOf } from '../parts';
import { moves, wander } from './movement';
import { MOTION_PORT } from './sounds';
import { createSongPart, songRole, songTracks } from '../song';
import { generateArpGrid } from './params';
import type { Genre } from '../genres';
import type { AutoLane, AutoPoint, Cable, Development, ModuleState, ModuleType, Patch, Song, SongPart, Variant } from '../types';

/** How likely each melodic part gets its own slow cutoff LFO, per genre family (default 0.55). */
const MOTION: Record<string, number> = {
  ambient: 0.9, dub: 0.8, melodic: 0.75, trance: 0.7, proghouse: 0.7, deephouse: 0.65, minimal: 0.65, detroit: 0.6, acid: 0.7,
  house: 0.45, psytrance: 0.9, dubtechno: 0.9, dubstep: 0.3, nudisco: 0.4, triphop: 0.35, krautrock: 0.75,
  industrial: 0.45, hardtechno: 0.15, hardgroove: 0.35, ebm: 0.45, chaos: 0.6, berlin: 0.55,
};
const CUT_TARGETS: ModuleType[] = ['bass', 'acid', 'lead', 'pad', 'lowpass', 'highpass', 'drone', 'noise'];

export function addMotion(p: Patch, g: Genre, rng: Rng): Patch {
  if (moves(g)) return wander(p, rng);
  const kraut = (g.family ?? g.id) === 'krautrock'; // (no surprises: the filter opens and closes over two bars, again and again)
  const chance = MOTION[g.family ?? g.id] ?? 0.55;
  const fed = new Set(p.cables.filter((c) => c.to.port === 'cut').map((c) => c.to.module));
  const along = alongside(p);
  const modules = [...p.modules];
  const cables: Cable[] = [...p.cables];
  // the new LFOs stack in the control column under whatever is there
  let y = Math.max(40, ...modules.filter((m) => m.x < 200 && m.rack !== 'master').map((m) => m.y + estimateHeight(m.type) + 30));
  for (const t of p.modules) {
    if (t.rack === 'master' || t.locked || fed.has(t.id)) continue;
    // a sub under another source stands still; what plays on top of it (or of a soft lead) moves
    const port = !along.has(t.id) && CUT_TARGETS.includes(t.type) ? 'cut' : MOTION_PORT[t.type];
    if (!port || deskOf(p, t) || !rng.chance(port === 'cut' ? chance : Math.max(chance, 0.7))) continue;
    const lfo: ModuleState = {
      ...createModule('lfo', 40, y),
      params: {
        shape: rng.pick(kraut ? ['sine', 'triangle'] : ['sine', 'sine', 'triangle', 'sawtooth', 'random']),
        rate: kraut ? '8' : rng.pick(['16', '32', '32']), // a cycle every 4 or 8 bars
        depth: Math.round(rng.range(t.type === 'pad' || t.type === 'drone' ? 0.25 : 0.15, t.type === 'bass' || t.type === 'acid' ? 0.35 : 0.5) * 100) / 100,
      },
    };
    if (t.rack) lfo.rack = t.rack;
    y += estimateHeight('lfo') + 30;
    modules.push(lfo);
    cables.push({ id: newId('c'), from: { module: lfo.id, port: 'out' }, to: { module: t.id, port } });
  }
  return { ...p, modules, cables };
}

type Section = { name: string; bars: number; plays: ModuleType[] };

/** Styles made of figures that repeat exactly: fills are rare there. */
const STEADY = ['krautrock', 'motorik', 'ambient', 'minimalwave', 'dubtechno', 'triphop'];
/** Styles that live from the room between the hits: nothing is added on top the third time round, and a held bass note is never cut. */
const ROOMY = ['dubstep', 'triphop'];
const DEVELOPS: ModuleType[] = ['drums', 'drumseq', 'bass', 'acidseq', 'lead', 'chordarp'];

/**
 * Lets the sections of a generated song play their parts differently: the second half of a long section and the later drops
 * answer and lift what the first one played, a strip or a break thins it out, and the last bar before the band comes back is a fill.
 */
function developSections(p: Patch, song: Song, g: Genre, rng: Rng): Patch {
  const fam = g.family ?? g.id;
  const tracks = songTracks(p).filter((m) => DEVELOPS.includes(m.type) && m.rack !== 'master' && !m.locked && m.pattern);
  const made = new Map<string, Variant[]>();
  const use = (part: SongPart, m: ModuleState, how: Development['how']) => {
    if (part.muted.includes(m.id)) return;
    const list = made.get(m.id) ?? [];
    let v = list.find((x) => x.from!.how === how);
    if (!v) {
      v = { id: newId('var'), name: { lift: 'Lift', strip: 'Strip', answer: 'Answer', fill: 'Fill' }[how], params: {}, from: { how, seed: rng.seed() } };
      made.set(m.id, [...list, v]);
    }
    part.variants = { ...part.variants, [m.id]: v.id };
  };
  const role = (m: ModuleState) => songRole(m.type);
  const drums = tracks.filter((m) => role(m) === 'drums');
  const tune = tracks.filter((m) => role(m) === 'lead');
  const bass = tracks.filter((m) => role(m) === 'bass');
  /** an anthem is the same tune every time: that is what people sing along to */
  const sung = (m: ModuleState) => m.params.mode === 'anthem';
  const parts: SongPart[] = [];
  let big = 0;
  song.parts.forEach((part, i) => {
    const loud = /Groove|Riddim|Full|Drop|Bloom/.test(part.name);
    const halves = part.bars >= 16 ? [part.bars / 2, part.bars / 2] : [part.bars];
    halves.forEach((bars, h) => {
      const next = h + 1 < halves.length ? part : song.parts[(i + 1) % song.parts.length];
      const s: SongPart = h === 0 ? { ...part, bars } : { ...createSongPart(`${part.name} +`, bars, part.muted) };
      const pass = big + h; // how often the band has played: first as written, then answered, then lifted too
      if (loud && pass > 0) {
        if (pass > 1 && fam !== 'ambient' && fam !== 'dubtechno' && fam !== 'krautrock' && !ROOMY.includes(fam)) for (const m of drums) use(s, m, 'lift');
        for (const m of tune) if (!sung(m) && (pass % 2 === 1 || pass > 2)) use(s, m, 'answer');
        for (const m of bass) use(s, m, pass % 2 === 1 || fam === 'krautrock' || ROOMY.includes(fam) ? 'answer' : 'lift');
      } else if (/Strip/.test(part.name)) for (const m of [...drums, ...bass]) use(s, m, 'strip');
      else if (/Break|Air|Dub/.test(part.name)) {
        for (const m of tune) if (!sung(m)) use(s, m, 'answer');
        for (const m of drums) use(s, m, 'strip');
      }
      parts.push(s);
      // the last bar: a fill, when the drums play on into the next section
      const hitters = drums.filter((m) => !next.muted.includes(m.id) && !s.muted.includes(m.id));
      if (s.bars >= 4 && hitters.length && rng.chance(STEADY.includes(fam) ? 0.2 : 0.8)) {
        s.bars -= 1;
        const fill: SongPart = { ...createSongPart('Fill', 1, s.muted), ...(s.variants ? { variants: { ...s.variants } } : {}) };
        for (const m of hitters) use(fill, m, 'fill');
        parts.push(fill);
      }
    });
    if (loud) big += halves.length;
  });
  return { ...p, song: { ...song, parts }, modules: p.modules.map((m) => (made.has(m.id) ? { ...m, variants: [...(m.variants ?? []), ...made.get(m.id)!] } : m)) };
}

/** A generated rack with its song: the sections, each part developed from one to the next. */
export function addSong(p: Patch, g: Genre, rng: Rng): Patch {
  const song = arrangeSong(p, g, rng);
  return song.enabled ? developSections(p, song, g, rng.fork(0xde7e109)) : { ...p, song };
}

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
  if (fam === 'hardstyle')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 8, plays: all },
      { name: 'Break', bars: 8, plays: ['pad', 'lead'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums', 'bass'] },
    ];
  if (fam === 'hardtechno')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 16, plays: all },
      { name: 'Break', bars: 4, plays: ['lead', 'pad'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums'] },
    ];
  if (fam === 'techhouse')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 16, plays: all },
      { name: 'Break', bars: 4, plays: ['bass', 'lead', 'pad'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums'] },
    ];
  if (fam === 'hardgroove')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Break', bars: 4, plays: ['bass', 'lead', 'pad'] },
    ];
  if (fam === 'dubtechno')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 16, plays: all },
      { name: 'Strip', bars: 8, plays: ['drums', 'pad'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Break', bars: 8, plays: ['bass', 'pad'] },
    ];
  if (fam === 'dubstep')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Break', bars: 4, plays: ['pad'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums'] },
      { name: 'Break 2', bars: 8, plays: ['bass', 'pad'] },
      { name: 'Drop 2', bars: 16, plays: all },
    ];
  if (fam === 'nudisco')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 16, plays: all },
      { name: 'Break', bars: 8, plays: ['bass', 'pad', 'lead'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums', 'bass'] },
    ];
  if (fam === 'triphop')
    return [
      { name: 'Groove', bars: 8, plays: ['drums', 'bass'] },
      { name: 'Full', bars: 16, plays: all },
      { name: 'Break', bars: 8, plays: ['pad', 'lead'] },
      { name: 'Drop', bars: 16, plays: all },
      { name: 'Strip', bars: 4, plays: ['drums', 'bass'] },
    ];
  if (fam === 'krautrock') {
    // one thing after another joins in, stays a while and leaves again
    const [first, second]: ModuleType[] = rng.chance(0.6) ? ['lead', 'pad'] : ['pad', 'lead'];
    return [
      { name: 'Groove', bars: 4, plays: ['drums', 'bass'] },
      { name: 'Layer', bars: 4, plays: ['drums', 'bass', first] },
      { name: 'Full', bars: 8, plays: all },
      { name: 'Layer 2', bars: 4, plays: rng.pick<ModuleType[]>([['drums', 'bass'], ['drums', second], ['drums', 'bass', second]]) },
      { name: 'Break', bars: 4, plays: rng.pick<ModuleType[]>([['bass', 'lead'], ['lead', 'pad'], ['bass', 'pad', 'lead']]) },
      { name: 'Full 2', bars: 16, plays: all },
    ];
  }
  const breakPlays: ModuleType[] = rng.pick([['pad', 'lead'], ['pad', 'lead', 'bass'], ['drums', 'pad']] as ModuleType[][]);
  const strip: ModuleType[] = rng.pick([['drums', 'bass'], ['drums', 'bass', 'pad'], ['drums']] as ModuleType[][]);
  const long = fam === 'trance' || fam === 'proghouse' || fam === 'melodic' || fam === 'psytrance' ? 16 : 8;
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

/** Styles that play their chords as short stabs, or as a rhythmic pulse; the others hold them. */
const STABS = ['deephouse', 'dub', 'detroit', 'minimal', 'electro', 'ukg', 'industrial', 'ebm', 'acid', 'hardtechno'];
const PULSES = ['trance', 'melodic', 'proghouse', 'synthpop', 'italo', 'hardstyle'];

/**
 * Fills a rack out to a whole track: whatever role it lacks gets a voice on its own row under the rack, quiet in the
 * mix and placed in the stereo field. Each take picks its own voices, so two racks of one style differ.
 *  - tops: a shaker (and an open hat when there is no drum machine) from Euclid rhythms;
 *  - perc: a Euclid rhythm (odd lengths, so it drifts against the 4/4) playing Perc 4 voices;
 *  - chords: a pad, as stabs, a pulse or held, depending on the style;
 *  - hook: when nothing plays a melody, a Chord Arp or a Rand Mem line on a VCO through a low pass gate and delay;
 *  - atmos: noise through a sweeping Sieve, or a drone;
 *  A rack that is large already (`lean`) goes without the atmosphere.
 *  - an acid line also gets a stereo echo send, so it is not stuck dead centre.
 */
export function addLayers(p: Patch, g: Genre, rng: Rng, lean = false): Patch {
  const fam = g.family ?? g.id;
  const beat = fam !== 'ambient';
  const easy = isEasyDnb(g);
  // krautrock is clean: nothing is added to fill it up, but the slow one gets a second block of wood that answers the first
  const kraut = fam === 'krautrock';
  if (kraut && g.character !== 'wood') return p;
  const mod = [...p.modules];
  const cables: Cable[] = [...p.cables];
  const main = mod.filter((m) => m.rack !== 'master');
  const clock = main.find((m) => m.type === 'clock');
  const out = main.find((m) => m.type === 'output');
  if (!clock || !out) return p;
  const along = alongside(p);
  const has = (...t: ModuleType[]) => main.some((m) => t.includes(m.type) && !along.has(m.id));
  let y = Math.max(...main.map((m) => m.y + estimateHeight(m.type))) + 60;
  const add = (type: ModuleType, x: number, params: Record<string, number | string | boolean>) => {
    const m: ModuleState = { ...createModule(type, x, y), params: { ...createModule(type, 0, 0).params, ...params } };
    mod.push(m);
    return m;
  };
  const wire = (a: ModuleState, ap: string, b: ModuleState, bp: string) => cables.push({ id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 100) / 100;
  const row = (types: ModuleType[]) => (y += Math.max(...types.map((t) => estimateHeight(t))) + 50);
  const side = rng.chance(0.5) ? 1 : -1;
  const dub = fam === 'dub';
  const broken = fam === 'dnb' || fam === 'ukg'; // (their chords sit higher, out of the way of the bass)

  if (kraut) {
    // (sixteen steps, so it comes round the same in every bar)
    const eu = add('euclid', 250, { steps: 16, pulses: rng.pick([3, 3, 5]), rotate: rng.int(1, 13), prob: 1 });
    const low = add('fmdrum', 620, { pitch: Math.round(rng.range(260, 420)), fm: R(0.05, 0.15), modRatio: R(1.4, 2.4), decay: R(0.06, 0.12), snap: R(0.1, 0.3), drive: 0, level: R(0.34, 0.44), pan: -side * R(0.2, 0.4) });
    wire(clock, 's16', eu, 'clk');
    wire(eu, 'hit', low, 'trig');
    wire(low, 'out', out, 'in');
    return { ...p, modules: mod, cables };
  }

  // hard techno stays bare: its own drums roll in sixteenths already, and the room belongs to the kick, the rumble and the screech
  const bare = fam === 'hardtechno';
  // hard groove: its percussion is the hook, so it gets voices of its own below, and no shaker, drifting figure, chords or filler line
  const rolls = fam === 'hardgroove';
  // psytrance and dub techno have their own top end; house brings its open hat and its hook itself
  const psy = fam === 'psytrance';
  const echo = fam === 'dubtechno';
  const house = fam === 'house';
  // dubstep and trip hop live from the room between the hits; nu disco has its open hat and its tune, and gets congas of its own
  const roomy = ROOMY.includes(fam);
  const disco = fam === 'nudisco';
  if (beat) {
    if (!psy && !echo && !broken && !bare && !rolls && !roomy && fam !== 'hardstyle') { // (a broken beat has the pulse of its second drummer: breaks.ts; hardstyle keeps its top end for the claps and the open hats)
      const shaker = add('euclid', 250, { steps: 16, pulses: dub ? rng.int(5, 7) : rng.int(9, 13), rotate: rng.int(0, 3), prob: R(0.85, 1) });
      const sh = add('metal', 620, { metalMode: 'closed', tune: R(0.6, 0.9), decay: R(0.06, 0.18), tone: R(0.65, 0.9), grit: R(0.1, 0.5), level: R(0.34, 0.46), pan: side * R(0.45, 0.75) });
      wire(clock, 's16', shaker, 'clk');
      wire(shaker, 'hit', sh, 'trig');
      wire(sh, 'out', out, 'in');
      row(['euclid', 'metal']);
    }
    const full = lean && mod.length > 28;
    if (!has('drums', 'drumseq') || (!bare && !psy && !echo && !house && !roomy && !disco && !easy && rng.chance(0.3) && !full)) {
      const off = add('euclid', 250, { steps: 4, pulses: 1, rotate: 2, prob: 1 });
      const oh = add('metal', 620, { metalMode: 'open', tune: R(0.45, 0.7), decay: R(0.2, 0.4), tone: R(0.55, 0.8), grit: R(0.1, 0.3), level: R(0.28, 0.38), pan: -side * R(0.35, 0.6) });
      wire(clock, 's16', off, 'clk');
      wire(off, 'hit', oh, 'trig');
      wire(oh, 'out', out, 'in');
      row(['euclid', 'metal']);
    }
    if (!easy && !has('perc4') && !full && !bare && !rolls && !psy && !echo && !roomy && !disco && fam !== 'hardstyle') {
      const steps = rng.pick([5, 7, 9, 11, 13]);
      const eu = add('euclid', 250, { steps, pulses: Math.max(2, Math.round(steps * R(0.35, 0.55))), rotate: rng.int(0, steps - 1), prob: R(0.75, 1) });
      const pc = add('perc4', 620, { tune: R(140, 520), pspread: R(0.3, 0.8), fm: R(0.2, 0.6), decay: R(0.15, 0.4), noise: R(0.1, 0.4), vari: rng.int(0, 7), level: R(0.26, 0.36), pan: -side * R(0.45, 0.75) });
      wire(clock, 's16', eu, 'clk');
      wire(eu, 'hit', pc, rng.pick(['trig2', 'trig3']));
      if (rng.chance(0.4)) wire(eu, 'inv', pc, 'trig4');
      wire(pc, 'out', out, 'in');
      row(['euclid', 'perc4']);
    }
    if (psy && !full) {
      // zaps: a short, hard FM drop that comes round against the bar
      const eu = add('euclid', 250, { steps: rng.pick([11, 13, 15]), pulses: rng.int(1, 2), rotate: rng.int(1, 9), prob: R(0.7, 1) });
      const zap = add('fmdrum', 620, { pitch: Math.round(rng.range(350, 900)), fm: R(0.6, 0.9), modRatio: R(1.5, 4), decay: R(0.06, 0.16), snap: R(0.6, 0.9), drive: R(0.1, 0.4), level: R(0.24, 0.34), pan: side * R(0.35, 0.65) });
      wire(clock, 's16', eu, 'clk');
      wire(eu, 'hit', zap, 'trig');
      wire(zap, 'out', out, 'in');
      row(['euclid', 'fmdrum']);
    }
    if (disco && !full) {
      // congas, a figure of a bar that comes round the same
      const eu = add('euclid', 250, { steps: 16, pulses: rng.pick([5, 7]), rotate: rng.int(1, 7), prob: 1 });
      const pc = add('perc4', 620, { tune: Math.round(rng.range(200, 320)), pspread: R(0.25, 0.5), fm: R(0.05, 0.2), fdbk: 0, decay: R(0.14, 0.26), noise: R(0.03, 0.1), vari: rng.int(0, 7), level: R(0.3, 0.4), pan: -side * R(0.35, 0.6) });
      wire(clock, 's16', eu, 'clk');
      wire(eu, 'hit', pc, 'trig2');
      wire(eu, 'inv', pc, 'trig4');
      wire(pc, 'out', out, 'in');
      row(['euclid', 'perc4']);
    }
    if (rolls) {
      // toms low to one side, congas to the other, each sixteen steps long so that the bar comes round the same
      for (const [port, pulses, lo, hi, where] of [['trig1', [3, 5], 85, 140, side], ['trig2', [7, 9], 210, 330, -side]] as [string, number[], number, number, number][]) {
        const eu = add('euclid', 250, { steps: 16, pulses: rng.pick(pulses), rotate: rng.int(1, 7), prob: 1 });
        const pc = add('perc4', 620, { tune: Math.round(rng.range(lo, hi)), pspread: R(0.2, 0.45), fm: R(0.1, 0.3), fdbk: R(0, 0.15), decay: R(0.18, 0.35), noise: R(0.03, 0.15), vari: rng.int(0, 7), level: R(0.42, 0.52), pan: where * R(0.35, 0.6) });
        wire(clock, 's16', eu, 'clk');
        wire(eu, 'hit', pc, port);
        wire(pc, 'out', out, 'in');
        row(['euclid', 'perc4']);
      }
      const beats = add('euclid', 250, { steps: 4, pulses: 1, rotate: 2, prob: 1 });
      const ride = add('metal', 620, { metalMode: 'ride', tune: R(0.45, 0.7), decay: R(0.2, 0.4), tone: R(0.55, 0.8), grit: R(0.1, 0.3), level: R(0.26, 0.34), pan: side * R(0.2, 0.4) });
      wire(clock, 's16', beats, 'clk');
      wire(beats, 'hit', ride, 'trig');
      wire(ride, 'out', out, 'in');
      row(['euclid', 'metal']);
    }
  }

  // (tech house is dry: it has chords only when the rack brought its own)
  if (!has('pad') && !bare && !rolls && !psy && !echo && !house && fam !== 'techhouse') {
    const movement = STABS.includes(fam) ? 'stab' : PULSES.includes(fam) ? 'pulse' : 'swell';
    const pad = add('pad', 250, { movement, wave: rng.pick(['saw', 'saw', 'square', 'triangle']), octave: broken ? 4 : rng.pick([3, 3, 4]), detune: R(9, 18), cutoff: Math.round(dub ? rng.range(1800, 3800) : broken ? rng.range(3000, 4800) : rng.range(900, 2600)), level: dub ? R(0.34, 0.44) : R(0.22, 0.32) });
    const rv = add('reverb', 960, { size: R(2, 4.5), mix: R(0.3, 0.45), stereo: 'stereo' });
    wire(clock, 'out', pad, 'clk');
    if (movement === 'stab') {
      const dl = add('delay', 620, { time: rng.pick(['0.75', '1.5']), feedback: R(0.3, 0.5), tone: R(2000, 4500), mix: R(0.25, 0.4), stereo: 'stereo', pingpong: true });
      wire(pad, 'out', dl, 'in');
      wire(dl, 'out', rv, 'in');
    } else wire(pad, 'out', rv, 'in');
    wire(rv, 'out', out, 'in');
    row(['pad', 'reverb']);
  }

  if (!easy && !has('lead', 'chordarp', 'multiseq', 'acid') && !rolls && !echo && !house && !roomy && !disco) {
    const random = rng.chance(0.4);
    const src = random
      ? add('randmem', 250, { memory: 0.5, length: rng.pick([6, 8, 12, 16]), tmode: rng.pick(['drums', 'cluster', 'coin']), xspread: R(0.3, 0.6), xbias: R(0.45, 0.65) })
      : add('chordarp', 250, { arpLen: rng.pick([8, 16]), chordType: rng.pick(['triad', 'seventh', 'sus']), every: rng.pick([1, 2]), oct: rng.pick([0, 1]), gate: R(0.2, 0.45) });
    if (!random) src.pattern = generateArpGrid(rng);
    const vco = add('vco', 620, { wave: rng.pick(['saw', 'square', 'triangle']), level: R(0.36, 0.5) });
    const lpg = add('lpg', 960, { resp: R(0.3, 0.7), mode: 'both' });
    const dly = add('delay', 1190, { time: rng.pick(['0.75', '1.5']), feedback: R(0.35, 0.55), tone: R(3500, 8000), mix: R(0.3, 0.45), stereo: 'stereo', pingpong: true });
    wire(clock, rng.pick(['s8', 's16']), src, random ? 'tclk' : 'clk');
    wire(src, random ? 'x1' : 'cv', vco, 'note');
    wire(src, random ? 't1' : 'gate', lpg, 'trig');
    wire(vco, 'out', lpg, 'in');
    wire(lpg, 'out', dly, 'in');
    wire(dly, 'out', out, 'in');
    row([random ? 'randmem' : 'chordarp', 'vco', 'lpg', 'delay']);
  }

  const acid = main.find((m) => m.type === 'acid' && !along.has(m.id));
  if (acid) {
    const send = add('vca', 620, { level: R(0.22, 0.34) });
    const dl = add('delay', 960, { time: '0.75', feedback: R(0.35, 0.5), tone: R(3000, 6000), mix: 1, stereo: 'stereo', pingpong: true });
    wire(acid, 'out', send, 'in');
    wire(send, 'out', dl, 'in');
    wire(dl, 'out', out, 'in');
    row(['vca', 'delay']);
  }

  if (fam === 'triphop') {
    // the record it was taken from
    const old = add('weather', 250, { weather: rng.pick(['crackle', 'crackle', 'dust']), density: R(0.3, 0.6), tone: R(0.35, 0.6), body: R(0.2, 0.45), drift: R(0.1, 0.3), spread: R(0.5, 0.8), level: R(0.3, 0.42) });
    wire(old, 'out', out, 'in');
    row(['weather']);
  } else if (!has('noise', 'drone') && (!lean || ((psy || echo || roomy) && mod.length < 30)) && !bare && fam !== 'hardstyle') {
    if (fam === 'ambient' || rng.chance(rolls ? 0.08 : psy || roomy ? 0.6 : 0.25)) {
      const dr = add('drone', 250, { wave: rng.pick(['saw', 'triangle']), interval: rng.pick(['root', 'fifth']), detune: R(8, 18), cutoff: Math.round(rng.range(400, 1100)), level: R(0.14, 0.22) });
      const ch = add('chorus', 620, { rate: R(0.15, 0.6), depth: R(0.5, 0.9), mix: 0.6, stereo: 'stereo' });
      wire(dr, 'out', ch, 'in');
      wire(ch, 'out', out, 'in');
      row(['drone', 'chorus']);
    } else {
      const nz = add('noise', 250, { colour: rng.pick(['pink', 'white']), level: R(0.1, 0.18), pan: -side * R(0.2, 0.4) });
      const sv = add('sieve', 620, { freq: R(500, 2500), spacing: R(0.35, 0.65), count: rng.int(4, 8), mode: rng.pick(['peak', 'notch']), rate: R(0.03, 0.12), ssweep: R(0.3, 0.7), spread: R(0.5, 0.9), mix: 1 });
      Object.assign(nz.params, airOf(nz, sv));
      wire(nz, 'out', sv, 'in');
      wire(sv, 'out', out, 'in');
      row(['noise', 'sieve']);
    }
  }
  return { ...p, modules: mod, cables };
}

/**
 * Transitions, drawn as automation: a noise riser climbing into each drop, and the chords' filter closing at the top
 * of a break and opening again by its end. `quiet`: without the riser.
 */
export function addTransitions(p: Patch, rng: Rng, quiet = false): Patch {
  const { parts } = p.song;
  const out = p.modules.find((m) => m.type === 'output' && m.rack !== 'master');
  if (!p.song.enabled || !out) return p;
  const starts: number[] = [];
  let at = 0;
  for (const part of parts) {
    starts.push(at);
    at += part.bars;
  }
  const tick = 1 / 16;
  const lanes: AutoLane[] = [];
  const modules = [...p.modules];
  const cables = [...p.cables];
  const drops = parts.map((part, i) => (/(Drop|Full|Bloom)[ 0-9]*$/.test(part.name) && i > 0 ? starts[i] : -1)).filter((b) => b >= 4);
  if (drops.length && !quiet) {
    const y = Math.max(...modules.filter((m) => m.rack !== 'master').map((m) => m.y + estimateHeight(m.type))) + 60;
    const riser: ModuleState = { ...createModule('noise', 250, y), params: { ...createModule('noise', 0, 0).params, colour: 'white', level: 0, tone: 2000 } };
    modules.push(riser);
    cables.push({ id: newId('c'), from: { module: riser.id, port: 'out' }, to: { module: out.id, port: 'in' } });
    const top = Math.round(rng.range(0.16, 0.24) * 100) / 100;
    const level: AutoPoint[] = [{ bar: 0, v: 0 }];
    const tone: AutoPoint[] = [{ bar: 0, v: 900 }];
    for (const b of drops) {
      const from = b - (b >= 8 ? 4 : 2);
      level.push({ bar: from, v: 0 }, { bar: b - tick, v: top }, { bar: b, v: 0 });
      tone.push({ bar: from, v: 900 }, { bar: b - tick, v: 11000 }, { bar: b, v: 900 });
    }
    lanes.push({ id: newId('auto'), module: riser.id, param: 'level', points: level });
    lanes.push({ id: newId('auto'), module: riser.id, param: 'tone', points: tone });
  }
  const pad = p.modules.find((m) => m.type === 'pad' && m.rack !== 'master' && !m.locked);
  const br = parts.findIndex((part) => /Break|Air|Dub$/.test(part.name));
  if (pad && br > 0 && typeof pad.params.cutoff === 'number') {
    const base = pad.params.cutoff;
    const from = starts[br];
    const to = from + parts[br].bars + (parts[br + 1]?.name === 'Fill' ? 1 : 0);
    lanes.push({
      id: newId('auto'), module: pad.id, param: 'cutoff',
      points: [{ bar: 0, v: base, hold: true }, { bar: from, v: Math.round(base * 0.3) }, { bar: to - tick, v: Math.round(Math.min(8000, base * 2)) }, { bar: to, v: base }],
    });
  }
  if (!lanes.length) return p;
  return { ...p, modules, cables, song: { ...p.song, automation: lanes } };
}
