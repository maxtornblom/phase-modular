// Keeps a generated rack at a size a person can read. What goes first is what nobody would miss: the air behind the mix, the second
// open hat, an odd percussion line, a colour in a chain that has others.
import { alongside } from '../parts';
import type { ModuleState, ModuleType, Patch } from '../types';

export const MOST_MODULES = 34;

/** Takes modules out; `through`: an effect in a line leaves its cable joined. Sections, clips and automation forget them too. */
function take(p: Patch, gone: string[], through = false): Patch {
  const out = new Set(gone);
  const cables = p.cables.flatMap((c) => {
    if (!out.has(c.from.module)) return out.has(c.to.module) ? [] : [c];
    const into = through && c.from.port === 'out' ? p.cables.find((x) => x.to.module === c.from.module && x.to.port === 'in') : undefined;
    return into && !out.has(c.to.module) ? [{ ...c, from: into.from }] : [];
  });
  const song = {
    ...p.song,
    parts: p.song.parts.map((s) => ({ ...s, muted: s.muted.filter((id) => !out.has(id)), ...(s.variants ? { variants: Object.fromEntries(Object.entries(s.variants).filter(([id]) => !out.has(id))) } : {}) })),
    ...(p.song.automation ? { automation: p.song.automation.filter((l) => !out.has(l.module)) } : {}),
  };
  return { ...p, modules: p.modules.filter((m) => !out.has(m.id)), cables, song };
}

const COLOURS: ModuleType[] = ['bitcrusher', 'flanger', 'chorus'];

/** `pumps`: the ducks are part of the style and stay. */
export function slim(p: Patch, fresh: (m: ModuleState) => boolean, most = MOST_MODULES, pumps = false): Patch {
  let q = p;
  const own = (...t: ModuleType[]) => q.modules.filter((m) => t.includes(m.type) && fresh(m));
  /** what plays these modules, or what they play into, and nothing else */
  const only = (ids: string[], type: ModuleType, side: 'before' | 'after') =>
    own(type).filter((m) => {
      const ends = q.cables.filter((c) => (side === 'before' ? c.from : c.to).module === m.id && (side === 'before' || c.to.port === 'in')).map((c) => (side === 'before' ? c.to : c.from).module);
      return ends.length > 0 && ends.every((id) => ids.includes(id));
    }).map((m) => m.id);
  const riser = new Set((p.song.automation ?? []).filter((l) => l.param === 'level').map((l) => l.module));
  const kit = () => own('drums', 'drumseq').length > 0;
  const steps: (() => [string[], boolean?] | undefined)[] = [
    // air
    () => { const m = own('noise', 'drone').find((x) => !riser.has(x.id)); return m && [[m.id, ...only([m.id], 'sieve', 'after'), ...only([m.id], 'chorus', 'after')]]; },
    // an open hat of its own beside a drum machine that has one
    () => { const m = kit() ? own('metal').find((x) => x.params.metalMode === 'open' && only([x.id], 'euclid', 'before').length) : undefined; return m && [[m.id, ...only([m.id], 'euclid', 'before')]]; },
    ...COLOURS.map((t) => () => {
      const m = own(t).find((x) => q.cables.filter((c) => c.to.module === x.id && c.to.port === 'in').length === 1 && !alongside(q).has(x.id));
      return m && ([[m.id], true] as [string[], boolean]);
    }),
    () => { const m = own('perc4')[0]; return m && kit() ? [[m.id, ...only([m.id], 'euclid', 'before')]] : undefined; },
    // the shaker, where the drums have hats
    () => { const m = kit() ? own('metal').find((x) => x.params.metalMode !== 'open' && only([x.id], 'euclid', 'before').length) : undefined; return m && [[m.id, ...only([m.id], 'euclid', 'before')]]; },
    ...[0, 1].map(() => () => { const m = own('lfo')[0]; return m && ([[m.id]] as [string[]]); }),
  ];
  // still too many: effects in the lines, one at a time
  const inline = (t: ModuleType) => own(t).find((x) => q.cables.filter((c) => c.to.module === x.id && c.to.port === 'in').length === 1 && q.cables.some((c) => c.from.module === x.id && c.from.port === 'out') && !alongside(q).has(x.id));
  for (const t of [...COLOURS, 'compressor', ...(pumps ? ['delay'] : ['duck', 'duck', 'duck'])] as ModuleType[]) steps.push(() => { const m = inline(t); return m && [[m.id], true]; });
  for (const step of steps) {
    if (q.modules.length <= most) break;
    const x = step();
    if (x) q = take(q, x[0], x[1]);
  }
  return q;
}
