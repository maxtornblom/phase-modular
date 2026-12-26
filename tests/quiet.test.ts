import { describe, expect, it } from 'vitest';
import { createEmptyPatch, createModule } from '../src/core/patch';
import type { ModuleState, ModuleType, Patch, SongPart } from '../src/core/types';
import { quietModules } from '../src/engine-client/quiet';

const mod = (id: string, type: ModuleType, params: ModuleState['params'] = {}, rack?: string): ModuleState => {
  const m = createModule(type, 0, 0);
  return { ...m, id, params: { ...m.params, ...params }, ...(rack ? { rack } : {}) };
};
const cable = (from: string, to: string, out = 'out', into = 'in') => ({ id: `${from}>${to}`, from: { module: from, port: out }, to: { module: to, port: into } });
const patch = (modules: ModuleState[], cables: Patch['cables'] = []): Patch => ({ ...createEmptyPatch(), modules, cables });
const section = (id: string, bars: number, muted: string[]): SongPart => ({ id, name: id, bars, muted });
const sorted = (ids: string[]) => [...ids].sort();

const plain = () => patch([mod('kit', 'drums'), mod('low', 'bass'), mod('top', 'lead', {}, 'r2'), mod('seq', 'drumseq'), mod('fx', 'reverb', {}, 'r2')]);
// a bass whose line also plays a voice of its own, both into the part's mixer
const split = () =>
  patch(
    [mod('low', 'bass'), mod('osc', 'vco'), mod('wob', 'lfo'), mod('desk', 'mixer', { part: true }), mod('out', 'output')],
    [cable('low', 'osc', 'nout', 'note'), cable('low', 'desk'), cable('osc', 'desk'), cable('wob', 'osc'), cable('desk', 'out')],
  );
const shared = () => {
  const p = split();
  return { ...p, modules: [...p.modules, mod('top', 'lead')], cables: [...p.cables, cable('top', 'desk')] };
};

describe('quietModules: the mixer', () => {
  it('is empty when everything plays', () => {
    expect(quietModules(plain())).toEqual({ always: [], parts: [] });
  });
  it('off silences that part, not what drives it', () => {
    expect(quietModules({ ...plain(), mixer: { off: ['kit', 'seq'], solo: [] } }).always).toEqual(['kit']);
  });
  it('solo silences the other parts', () => {
    expect(sorted(quietModules({ ...plain(), mixer: { off: [], solo: ['low'] } }).always)).toEqual(['kit', 'top']);
  });
  it('solo of a rack silences the parts outside it', () => {
    expect(sorted(quietModules({ ...plain(), mixer: { off: [], solo: ['rack:r2'] } }).always)).toEqual(['kit', 'low']);
  });
  it('a rack that is off silences its parts', () => {
    expect(quietModules({ ...plain(), mixer: { off: ['rack:r2'], solo: [] } }).always).toEqual(['top']);
  });
  it('a split part rests with its voices and its mixer', () => {
    expect(sorted(quietModules({ ...split(), mixer: { off: ['low'], solo: [] } }).always)).toEqual(['desk', 'low', 'osc', 'wob']);
  });
  it('a shared desk plays while one of its parts does', () => {
    expect(quietModules({ ...shared(), mixer: { off: ['low'], solo: [] } }).always).toEqual(['low']);
    expect(sorted(quietModules({ ...shared(), mixer: { off: ['low', 'top'], solo: [] } }).always)).toEqual(['desk', 'low', 'osc', 'top', 'wob']);
  });
});

describe('quietModules: the song', () => {
  const song = (p: Patch, parts: SongPart[], extra: Partial<Patch['song']> = {}): Patch => ({ ...p, song: { enabled: true, parts, ...extra } });

  it('lists what rests in each section', () => {
    expect(quietModules(song(plain(), [section('a', 4, ['kit', 'seq']), section('b', 8, [])])).parts).toEqual([
      { bars: 4, ids: ['kit', 'seq'] },
      { bars: 8, ids: [] },
    ]);
  });
  it('takes the voices along only when the whole desk rests', () => {
    const q = quietModules(song(shared(), [section('a', 4, ['low']), section('b', 4, ['low', 'top'])]));
    expect(q.parts[0].ids).toEqual(['low']);
    expect(sorted(q.parts[1].ids)).toEqual(['desk', 'low', 'osc', 'top', 'wob']);
    expect(q.always).toEqual([]);
  });
  it('follows the loop region', () => {
    const p = song(plain(), [section('a', 4, ['kit']), section('b', 4, ['low']), section('c', 4, ['top'])], { loop: { start: 6, len: 4 } });
    expect(quietModules(p).parts).toEqual([
      { bars: 2, ids: ['low'] },
      { bars: 2, ids: ['top'] },
    ]);
  });
  it('has no sections while the song is off', () => {
    const p = song(plain(), [section('a', 4, ['kit'])]);
    expect(quietModules({ ...p, song: { ...p.song, enabled: false } }).parts).toEqual([]);
  });
});
