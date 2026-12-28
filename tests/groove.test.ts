import { characterOf, isEasyDnb } from '../src/core/generate/characters';
import { acidFlatness, writeAcidPhrase } from '../src/core/generate/phrases';
import { afterAll, beforeEach, describe, expect, it } from 'vitest';
import { crowding, sounding, toScale, writeBass, writeLead } from '../src/core/generate/lines';
import { fader, faderKnob, mixKnobs, mixStems } from '../src/core/generate/mixdown';
import { addPartSetup, buildSetup } from '../src/core/generate/setup';
import { dress, type VoiceName } from '../src/core/generate/sounds';
import { kickPitch } from '../src/core/generate/rumble';
import { MOST_MODULES } from '../src/core/generate/slim';
import { BUILTIN_GENRES, getGenre } from '../src/core/genres';
import { deskOf, desks, dissolvePart, voiceOfPart } from '../src/core/parts';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { SPECS } from '../src/core/moduleSpecs';
import { Rng } from '../src/core/rng';
import { SCALES } from '../src/core/theory';
import type { ModuleState, NotePattern, Patch } from '../src/core/types';
import { toEnginePatch } from '../src/engine-client/protocol';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const styles = BUILTIN_GENRES.filter((g) => !g.free).map((g) => g.id);
const make = (genre: string, seed: number) => buildSetup(createEmptyPatch(), genre, new Rng(seed));
const racks = styles.flatMap((id) => Array.from({ length: 12 }, (_, s) => ({ id, s, p: make(id, s + 1) })));
const byType = (p: Patch, t: string) => p.modules.find((m) => m.type === t);
const pitches = (p: NotePattern) => new Set(p.steps.filter((s) => s.w > 0).map((s) => `${s.deg}/${s.oct}`)).size;
const even = (p: NotePattern) => {
  const on = sounding(p).map((x) => x.s);
  return new Set(on.map((s, i) => (on[(i + 1) % on.length] - s + p.length) % p.length)).size <= 1;
};
const fed = (p: Patch, m: ModuleState) => p.cables.some((c) => c.to.module === m.id && c.to.port === 'note');

describe('lines', () => {
  it('are phrases of two or four bars that move and breathe', () => {
    for (const style of ['rolling', 'pulse', 'offbeat', 'sub', 'dub', 'house', 'octave', 'eighths', 'arpbass', 'minimal', 'reese', 'stepbass', 'robot', 'wobble', 'disco', 'figure', 'running'])
      for (let s = 0; s < 60; s++) {
        const p = writeBass(new Rng(s), style);
        expect([32, 64]).toContain(p.length);
        expect(p.steps).toHaveLength(p.length);
        expect(pitches(p), style).toBeGreaterThan(1);
        const bars = Array.from({ length: p.length / 16 }, (_, b) => JSON.stringify(p.steps.slice(b * 16, b * 16 + 16)));
        expect(new Set(bars).size, `${style} ${s}: the last bar turns`).toBeGreaterThan(1);
        p.steps.forEach((x, i) => {
          if (x.slide) expect(p.steps[i + x.len].w).toBeGreaterThan(0); // a slide has a note to go to
          for (let k = 1; k < x.len && x.w > 0; k++) if (i + k < p.length) expect(p.steps[i + k].w).toBe(0); // one note at a time
        });
      }
    for (const mode of ['melody', 'riff', 'stab', 'cell', 'arp']) for (let s = 0; s < 60; s++) expect([32, 64]).toContain(writeLead(new Rng(s), mode).length);
  });

  it('land on the same notes in a scale of five', () => {
    const semis = (d: number, scale: string) => {
      const st = SCALES[scale].steps;
      return st[((d % st.length) + st.length) % st.length] + 12 * Math.floor(d / st.length);
    };
    for (const d of [0, 2, 4, 6, 7, 9, -1, -3]) expect(semis(toScale(d, 'minorPent'), 'minorPent')).toBe(semis(d, 'minor'));
    expect(toScale(5, 'dorian')).toBe(5);
  });

  it('no rack loops one note, or a bass with even gaps, outside the styles that ask for it', () => {
    let long = 0;
    let all = 0;
    let flat = 0;
    for (const { id, p } of racks) {
      const tonal = { scale: p.scale, harmony: p.harmony };
      for (const type of ['bass', 'lead']) {
        const m = byType(p, type);
        if (m?.pattern?.kind !== 'notes' || fed(p, m)) continue;
        all++;
        if (m.pattern.length > 16) long++;
        // (psytrance rolls on the root: that is its bass)
        if (!(type === 'bass' && id === 'psytrance')) expect(pitches(m.pattern), `${id} ${type} ${tonal.scale}`).toBeGreaterThan(1);
        if (type === 'bass' && even(m.pattern) && id !== 'krautrock' && id !== 'psytrance') flat++;
      }
    }
    expect(long).toBe(all);
    expect(flat / all).toBeLessThan(0.05);
  });

  it('the lead leaves room for the bass', () => {
    const near: number[] = [];
    const far: number[] = [];
    racks.forEach(({ p }, i) => {
      const [bass, lead] = [byType(p, 'bass'), byType(p, 'lead')];
      const other = byType(racks[(i + 17) % racks.length].p, 'lead');
      if (bass?.pattern?.kind !== 'notes' || lead?.pattern?.kind !== 'notes' || fed(p, lead) || other?.pattern?.kind !== 'notes') return;
      near.push(crowding(bass.pattern, lead.pattern, p.scale));
      far.push(crowding(bass.pattern, other.pattern, p.scale));
    });
    const mean = (a: number[]) => a.reduce((x, y) => x + y, 0) / a.length;
    expect(mean(near)).toBeLessThan(mean(far));
  });
});

describe('sounds', () => {
  it('every bass is wired, sounds, has its level knob in the mix, and the styles draw from several', () => {
    const used = new Map<string, Set<string>>();
    for (const { id, s, p } of racks) {
      const port = (m: string, id_: string, dir: string) => SPECS[p.modules.find((x) => x.id === m)!.type].ports.find((q) => q.id === id_ && q.dir === dir);
      for (const c of p.cables) expect(port(c.from.module, c.from.port, 'out')!.type, `${id} ${s} ${c.from.port}`).toBe(port(c.to.module, c.to.port, 'in')!.type);
      const bass = byType(p, 'bass') ?? byType(p, 'acid')!;
      const outs = [bass.id];
      for (let i = 0; i < outs.length; i++) for (const c of p.cables) if (c.from.module === outs[i] && c.from.port !== 'nout' && !outs.includes(c.to.module)) outs.push(c.to.module);
      expect(outs.map((x) => p.modules.find((m) => m.id === x)!.type)).toContain('output');
      const f = fader(p, bass);
      expect(mixKnobs(p).filter((k) => k.role === 'bass')).toEqual([{ module: f.id, param: faderKnob(f), role: 'bass', locked: false }]);
      const desk = bass.type === 'bass' ? deskOf(p, bass) : undefined;
      const over = desk && p.modules.find((m) => p.cables.some((c) => c.to.module === m.id && c.to.port !== 'in' && voiceOfPart(p, bass).has(c.from.module) && ['nout'].includes(c.from.port)))?.type;
      (used.get(id) ?? used.set(id, new Set()).get(id)!).add(over ?? bass.type);
      expect(p.modules.length).toBeLessThan(45);
    }
    expect([...used.values()].reduce((n, x) => n + x.size, 0) / used.size).toBeGreaterThan(2.5);
  });

  it('a part of several modules is one part: level, mute, solo, sections', () => {
    for (const name of ['fm', 'shelf', 'string', 'howl', 'gargle', 'swarm', 'acid', 'wobble'] as VoiceName[]) {
      const p0 = createEmptyPatch();
      const plain = addPartSetup({ ...p0, genre: 'krautrock' }, 'bass', new Rng(3));
      const bare = dissolvePart(plain, byType(plain, 'bass')!);
      const track = byType(bare, 'bass')!;
      const p = dress(bare, track, getGenre('minimal'), new Rng(5), name);
      const desk = deskOf(p, track)!;
      expect(desk, name).toBeTruthy();
      expect([...desks(p)]).toEqual([[desk.id, [track.id]]]);
      const master = (q: Patch) => toEnginePatch(q).modules.find((m) => m.id === desk.id)!.params.master;
      expect(master(p)).toBe(desk.params.master);
      expect(master({ ...p, mixer: { off: [track.id], solo: [] } })).toBe(0);
      expect(master({ ...p, mixer: { off: [], solo: ['other'] } })).toBe(0);
      const song = { enabled: true, parts: [{ id: 'a', name: 'A', bars: 4, muted: [] }, { id: 'b', name: 'B', bars: 4, muted: [track.id] }, { id: 'c', name: 'C', bars: 4, muted: [] }] };
      const lane = toEnginePatch({ ...p, song }).song.automation!.find((l) => l.module === desk.id)!;
      expect(lane.param).toBe('master');
      expect(lane.points.map((q) => q.v)).toEqual([desk.params.master, 0, desk.params.master]);
      expect(lane.points[1].step).toBe(64);
      expect(lane.points[2].step).toBeLessThanOrEqual(128);
      // and taken apart it is the plain module again
      const back = dissolvePart(p, track);
      expect(back.modules.map((m) => m.type).sort()).toEqual(bare.modules.map((m) => m.type).sort());
      expect(back.cables.map((c) => [c.from, c.to])).toEqual(expect.arrayContaining(bare.cables.map((c) => [c.from, c.to])));
      expect(parsePatch(serializePatch(p)).modules.find((m) => m.id === desk.id)!.params.part).toBe(true);
    }
  });

  it('mixers nobody marked as a part stay as they were on the way to the engine', () => {
    const { p } = racks.find((r) => byType(r.p, 'mixer') && !r.p.modules.some((m) => m.params.part))!;
    const off = toEnginePatch({ ...p, mixer: { off: [byType(p, 'bass')?.id ?? '', byType(p, 'lead')?.id ?? ''], solo: [] } });
    for (const m of p.modules.filter((x) => x.type === 'mixer')) expect(off.modules.find((x) => x.id === m.id)!.params).toEqual(m.params);
    expect(toEnginePatch(p).song.automation ?? []).toHaveLength((p.song.automation ?? []).length);
  });
});

describe('the rumble', () => {
  it('comes only where it belongs, hangs on the kicks, sits at the bottom and has its own role', () => {
    let seen = 0;
    for (let s = 1; s <= 40; s++)
      for (const id of styles) {
        const p = s <= 12 ? racks.find((r) => r.id === id && r.s === s - 1)!.p : ['berlin', 'detroit', 'acid', 'industrial'].includes(id) ? make(id, s) : null;
        const knob = p && mixKnobs(p).find((k) => k.role === 'rumble');
        if (!p || !knob) continue;
        seen++;
        expect(['berlin', 'detroit', 'acid', 'industrial', 'hardtechno', 'hardgroove']).toContain(id);
        const low = p.modules.find((m) => m.type === 'lowpass' && (m.params.cutoff as number) < 150)!;
        const duck = p.modules.find((m) => m.type === 'duck' && p.cables.some((c) => c.from.module === low.id && c.to.module === m.id))!;
        const kicks = p.cables.filter((c) => c.to.module === knob.module && c.to.port === 'trig').map((c) => c.from);
        expect(kicks).toHaveLength(1);
        expect(p.cables.filter((c) => c.to.module === duck.id && c.to.port === 'trig').map((c) => c.from)).toEqual(kicks);
        expect(p.cables.some((c) => c.from.module === duck.id && p.modules.find((m) => m.id === c.to.module)?.type === 'output')).toBe(true);
        const stem = mixStems(p).find((x) => x.role === 'rumble')!;
        expect(stem.keep).toContain(low.id);
      }
    expect(seen).toBeGreaterThan(30);
  });

  it('is tuned to the root of the key or its fifth, where a kick sits', () => {
    for (let key = 0; key < 12; key++) {
      const hz = kickPitch(key);
      expect(hz).toBeGreaterThanOrEqual(36);
      expect(hz).toBeLessThanOrEqual(52.5);
      const semis = ((Math.round(12 * Math.log2(hz / 16.3516)) - key) % 12 + 12) % 12;
      expect([0, 7]).toContain(semis);
    }
  });
});

describe('the Bass and Lead buttons', () => {
  const before = store.get();
  afterAll(() => store.set(before));
  beforeEach(() => store.set({ patch: createEmptyPatch() }));
  it('give the part another line and sound, whatever modules it had, and leave the rest of the rack alone', () => {
    const kinds = new Set<string>();
    for (let s = 1; s <= 14; s++) {
      const p = make(['melodic', 'dnb', 'electro', 'trance'][s % 4], s);
      store.set({ patch: p });
      for (const type of ['bass', 'lead'] as const) {
        const track = byType(store.get().patch, type);
        if (!track) continue;
        const was = store.get().patch;
        const own = voiceOfPart(was, track);
        actions.rollPart(type, 'replace');
        const now = store.get().patch;
        const me = now.modules.find((m) => m.id === track.id)!;
        expect(me.pattern).not.toEqual(track.pattern);
        const mine = voiceOfPart(now, me);
        kinds.add([...mine].map((id) => now.modules.find((m) => m.id === id)!.type).sort().join());
        const rest = (q: Patch, not: Set<string>) => q.modules.filter((m) => m.id !== track.id && !not.has(m.id)).map((m) => m.id);
        expect(rest(now, mine)).toEqual(rest(was, own));
        expect(now.modules.filter((m) => m.params.part).length).toBeLessThanOrEqual(2);
        for (const c of now.cables) expect(now.modules.some((m) => m.id === c.from.module) && now.modules.some((m) => m.id === c.to.module)).toBe(true);
        expect(now.cables.some((c) => c.from.module === (deskOf(now, me)?.id ?? me.id) && c.from.port === 'out')).toBe(true);
      }
    }
    expect(kinds.size).toBeGreaterThan(5);
  });
  it('removing a bass takes the modules it played with it; solo keeps them', () => {
    const { p } = racks.find((r) => byType(r.p, 'bass') && deskOf(r.p, byType(r.p, 'bass')!))!;
    const bass = byType(p, 'bass')!;
    const own = voiceOfPart(p, bass);
    store.set({ patch: p });
    actions.removeModule(bass.id);
    expect(store.get().patch.modules.some((m) => own.has(m.id) || m.id === bass.id)).toBe(false);
    store.set({ patch: p });
    actions.rollPart('bass', 'solo');
    const solo = store.get().patch;
    expect(byType(solo, 'bass')).toBeTruthy();
    expect(solo.modules.some((m) => m.type === 'drums' || m.type === 'lead')).toBe(false);
  });
});

it('the same seed gives the same rack', () => {
  const shape = (p: Patch) => {
    const at = new Map(p.modules.map((m, i) => [m.id, i]));
    return JSON.stringify([p.modules.map((m) => [m.type, m.params, m.pattern, m.x, m.y]), p.cables.map((c) => [at.get(c.from.module), c.from.port, at.get(c.to.module), c.to.port])]);
  };
  for (const id of styles) expect(shape(make(id, 77))).toBe(shape(make(id, 77)));
});

describe('acid lines', () => {
  const bars = (p: NotePattern) => Array.from({ length: p.length / 16 }, (_, b) => p.steps.slice(b * 16, b * 16 + 16));
  const key = (b: NotePattern['steps']) => b.map((s) => (s.w > 0 ? `${s.deg}/${s.oct}/${s.acc}/${s.slide}` : '-')).join();
  const lines = racks.filter((r) => r.id === 'acid').map(({ p }) => ({ p, m: byType(p, 'acidseq') ?? byType(p, 'bass')! }));

  it('develop over four bars: no two the same, all of one family', () => {
    for (const { m } of lines) {
      const line = m.pattern as NotePattern;
      expect(line.length).toBe(64);
      if (m.type === 'acidseq') expect(m.params.length).toBe(64);
      const four = bars(line);
      expect(new Set(four.map(key)).size).toBe(4);
      // the bars that come back keep most of the places of the first one
      const places = (b: NotePattern['steps']) => b.flatMap((s, i) => (s.w > 0 ? [i] : []));
      const first = new Set(places(four[0]));
      expect(Math.max(...four.slice(1).map((b) => places(b).filter((i) => first.has(i)).length / first.size))).toBeGreaterThan(0.7);
      line.steps.forEach((s, i) => s.slide && expect(s.w > 0 && line.steps[(i + 1) % 64].w > 0).toBe(true)); // a slide has a note to go to
    }
    expect(lines.some((l) => l.m.type === 'acidseq')).toBe(true);
  });

  it('the filter rides open before the drop', () => {
    for (const { p } of lines) {
      const ride = p.song.automation!.find((l) => l.param === 'cutoff' && ['acid', 'bass'].includes(p.modules.find((m) => m.id === l.module)!.type))!;
      expect(ride).toBeDefined();
      let at = 0;
      p.song.parts.forEach((s, i) => {
        at += s.bars;
        if (i > 0 && s.name !== 'Fill' && /^(Break|Strip)/.test(s.name) && /^(Drop|Full)/.test(p.song.parts[i + 1]?.name ?? '')) {
          const v = ride.points.filter((x) => x.bar <= at).pop()!.v;
          expect(v).toBeGreaterThanOrEqual(Number(p.modules.find((m) => m.id === ride.module)!.params.cutoff));
        }
      });
    }
  });

  it('an Acid Seq holds a bar unless it is told to hold more, and grows by repeating what it has', () => {
    actions.loadPatch(createEmptyPatch());
    const id = actions.addModule('acidseq', 0, 0);
    const now = () => store.get().patch.modules.find((m) => m.id === id)!;
    const one = (now().pattern as NotePattern).steps;
    expect([now().params.length, one.length]).toEqual([16, 16]);
    actions.setParam(id, 'length', 12);
    expect((now().pattern as NotePattern).steps).toEqual(one);
    actions.setParam(id, 'length', 40);
    const more = now().pattern as NotePattern;
    expect(more.steps).toHaveLength(48);
    expect(more.steps.slice(16, 32)).toEqual(one);
    expect(parsePatch(serializePatch(store.get().patch)).modules.find((m) => m.id === id)!.pattern).toEqual(more);
  });
});

describe('broken beats', () => {
  it('have a break behind the drums: ghost strokes around the snares, in the snare role, muted with the drums', () => {
    for (const { id, p } of racks.filter((r) => ['dnb', 'ukg'].includes(r.id))) {
      const seq = p.modules.find((m) => m.type === 'drumseq' && p.cables.some((c) => c.from.module === m.id && c.from.port === 'ch' && p.modules.find((x) => x.id === c.to.module)?.type === 'asnare'));
      expect(seq, id).toBeDefined();
      const played = p.cables.filter((c) => c.from.module === seq!.id).map((c) => c.to.module);
      for (const m of played) expect(mixKnobs(p).find((k) => k.module === m)?.role).toBe('snare');
      const { snare } = (seq!.pattern as { lanes: Record<string, { v: number[]; w: number[] }> }).lanes;
      if (!isEasyDnb(characterOf(p, getGenre(id)))) expect(snare.w.some((w, s) => w > 0 && s % 4 !== 0 && snare.v[s] < 0.8), id).toBe(true); // (the calmer ones may leave them out)
    }
  });

  it('the kick of a two-step leaves the third beat open', () => {
    for (const { p } of racks.filter((r) => r.id === 'ukg')) {
      const d = p.modules.find((m) => (m.type === 'drums' || m.type === 'drumseq') && m.params.style === 'ukg' && (m.pattern as { lanes: Record<string, { w: number[] }> }).lanes.kick.w[0] > 0);
      if (d) expect((d.pattern as { lanes: Record<string, { w: number[] }> }).lanes.kick.w[8]).toBe(0);
    }
  });
});

describe('movement and size', () => {
  it('a new sound for a part takes its rides along, and leaves none behind', () => {
    for (const { id, p } of racks.filter((r) => ['dnb', 'acid', 'detroit', 'trance'].includes(r.id))) {
      actions.loadPatch(p);
      const bass = byType(p, 'bass');
      if (!bass) continue;
      actions.rollPart('bass', 'replace');
      const q = store.get().patch;
      const ids = new Set(q.modules.map((m) => m.id));
      expect((q.song.automation ?? []).every((l) => ids.has(l.module)), id).toBe(true);
    }
  });

  const still = ['acid', 'berlin', 'detroit', 'electro', 'trance', 'dnb', 'ukg'];
  it('the styles that stood still get a slow modulator, a ride and a throw; every lane has its knob', () => {
    for (const { id, p } of racks) {
      for (const l of p.song.automation ?? []) {
        const m = p.modules.find((x) => x.id === l.module)!;
        const d = SPECS[m.type].params.find((x) => x.id === l.param)!;
        expect(d, `${id} ${m.type} ${l.param}`).toBeDefined();
        for (const [i, pt] of l.points.entries()) {
          expect(pt.v).toBeGreaterThanOrEqual(d.min!);
          expect(pt.v).toBeLessThanOrEqual(d.max!);
          if (i) expect(pt.bar).toBeGreaterThanOrEqual(l.points[i - 1].bar);
        }
      }
      const lanes = (p.song.automation ?? []).map((l) => l.module + l.param);
      expect(new Set(lanes).size).toBe(lanes.length);
      if (still.includes(id) && p.song.enabled) expect(lanes.length, id).toBeGreaterThanOrEqual(5);
    }
    for (const id of still) expect(racks.filter((r) => r.id === id && r.p.modules.some((m) => ['roamer', 'fourhills', 'threemoons'].includes(m.type))).length, id).toBeGreaterThan(6);
  });

  it('no rack is larger than a person can read, and none became thin', () => {
    for (const { id } of racks.slice(0, styles.length)) for (let s = 0; s < 25; s++) {
      const p = make(id, 900 + s * 31);
      expect(p.modules.length, id).toBeLessThanOrEqual(MOST_MODULES);
      const ids = new Set(p.modules.map((m) => m.id));
      expect(p.cables.every((c) => ids.has(c.from.module) && ids.has(c.to.module))).toBe(true);
      expect(p.song.parts.every((x) => x.muted.every((m) => ids.has(m)))).toBe(true);
      expect(new Set(mixKnobs(p).map((k) => k.role)).size, id).toBeGreaterThanOrEqual(id === 'ambient' ? 3 : 5);
    }
  });
});

describe('acid phrases', () => {
  it('never sit on one note for a bar, and leave room to breathe', () => {
    for (const pool of [[0, 12, 7], [0, 3, 7, 10], [0, 1, 12, 7], [0, 7, 2, 4, 6]])
      for (let seed = 1; seed <= 200; seed++) expect(acidFlatness(writeAcidPhrase(new Rng(seed * 6151), pool))).toBeLessThan(0.35);
  });
});
