import { describe, expect, it } from 'vitest';
import { createEmptyPatch, createModule } from '../src/core/patch';
import { toEnginePatch } from '../src/engine-client/protocol';
import type { Patch } from '../src/core/types';

function withChain(): Patch {
  const p = createEmptyPatch();
  const out = p.modules[0];
  const kick = createModule('drums', 0, 0);
  const bass = createModule('bass', 0, 0);
  const min = { ...createModule('masterin', 0, 0), rack: 'master' as const };
  const comp = { ...createModule('compressor', 0, 0), rack: 'master' as const };
  const mout = { ...createModule('masterout', 0, 0), rack: 'master' as const };
  const c = (id: string, a: string, ap: string, b: string, bp: string) => ({ id, from: { module: a, port: ap }, to: { module: b, port: bp } });
  return {
    ...p,
    modules: [out, kick, bass, min, comp, mout],
    cables: [c('c1', kick.id, 'out', out.id, 'in'), c('c2', bass.id, 'out', out.id, 'in'), c('c3', min.id, 'out', comp.id, 'in'), c('c4', comp.id, 'out', mout.id, 'in')],
  };
}

describe('master chain', () => {
  it('leaves a patch without a chain alone', () => {
    const p = createEmptyPatch();
    const e = toEnginePatch(p);
    expect(e.modules.map((m) => m.type)).toEqual(['output']);
  });

  it('feeds the track rack output into the first chain effect and ends in one Output', () => {
    const p = withChain();
    const e = toEnginePatch(p);
    const types = e.modules.map((m) => m.type);
    expect(types).not.toContain('masterin');
    expect(types).not.toContain('masterout');
    expect(types.filter((t) => t === 'output')).toHaveLength(1);
    const comp = p.modules.find((m) => m.type === 'compressor')!;
    const outId = p.modules.find((m) => m.type === 'output')!.id;
    const into = e.cables.filter((c) => c.to.module === comp.id).map((c) => c.from.module).sort();
    expect(into).toEqual(p.modules.filter((m) => m.type === 'drums' || m.type === 'bass').map((m) => m.id).sort());
    expect(e.cables.some((c) => c.from.module === comp.id && c.to.module === outId)).toBe(true);
    expect(e.modules.find((m) => m.id === outId)!.type).toBe('output');
    expect(new Set(e.cables.map((c) => c.id)).size).toBe(e.cables.length);
  });
});
