// Runtime copy of a melodic pattern that slowly evolves away from (and back to) its saved base.
import type { NotePattern, Pattern, Step } from '../../core/types';

const pick = <T,>(a: T[]) => a[Math.floor(Math.random() * a.length)];

export class NoteRuntime {
  private base?: NotePattern;
  private rt?: NotePattern;

  sync(p: Pattern | undefined) {
    const next = p && p.kind === 'notes' ? p : undefined;
    if (next !== this.base) {
      this.base = next;
      this.rt = next ? { ...next, steps: next.steps.map((s) => ({ ...s })) } : undefined;
    }
  }

  get length(): number {
    return this.rt?.length ?? 0;
  }

  step(i: number): Step | undefined {
    return this.rt?.steps[i % this.rt.length];
  }

  /** Called at each loop start. amount 0..1 controls how fast the pattern mutates. */
  evolve(amount: number) {
    if (!this.base || !this.rt || amount <= 0) return;
    if (Math.random() < amount * 0.15) {
      this.rt = { ...this.base, steps: this.base.steps.map((s) => ({ ...s })) };
      return;
    }
    if (Math.random() > amount) return;
    const n = 1 + Math.floor(Math.random() * amount * 3);
    for (let k = 0; k < n; k++) {
      const st = this.rt.steps[Math.floor(Math.random() * this.rt.length)];
      const r = Math.random();
      if (r < 0.45) st.deg += pick([-2, -1, 1, 2]);
      else if (r < 0.6) st.oct = st.oct ? 0 : Math.random() < 0.5 ? 1 : 0;
      else if (r < 0.85) {
        if (st.w > 0) st.w = 0;
        else Object.assign(st, { w: 0.8, deg: pick([0, 2, 4]), len: 1 });
      } else st.acc = !st.acc;
    }
  }
}
