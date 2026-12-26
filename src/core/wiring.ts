// What is asked about the cables of a rack, answered once per change of them. (On its own: the files that use it import each other.)
import type { ModuleState, Patch } from './types';

export type Wired = Pick<Patch, 'modules' | 'cables'>;

/** Remembers the last answer while nothing it can depend on changes: a turned knob asks the same questions about the cables again and again
 *  (and this runs in a slow JavaScript engine). Only for what follows from the wiring, not from knob values. */
export function byWiring<T>(ask: (p: Wired) => T): (p: Wired) => T {
  let last: Wired | undefined;
  let answer: T;
  const same = (a: ModuleState, b: ModuleState) => a === b || (a.id === b.id && a.type === b.type && a.rack === b.rack && a.params.part === b.params.part);
  return (p) => {
    if (last === p) return answer;
    if (!last || last.cables !== p.cables || last.modules.length !== p.modules.length || !p.modules.every((m, i) => same(m, last!.modules[i]))) answer = ask(p);
    last = p;
    return answer;
  };
}
