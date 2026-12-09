// One rAF loop that turns scheduled engine events into visual feedback at the moment they sound.
import { engine } from '../state/engine';
import { getSettings } from '../state/settings';
import { SONG_ACTIVITY_ID } from '../core/song';

type Fn = (value: number) => void;
const subs = new Map<string, Set<Fn>>();
const frameSubs = new Set<() => void>();

export function onActivity(id: string, fn: Fn): () => void {
  if (!subs.has(id)) subs.set(id, new Set());
  subs.get(id)!.add(fn);
  return () => subs.get(id)?.delete(fn);
}

export function onFrame(fn: () => void): () => void {
  frameSubs.add(fn);
  return () => frameSubs.delete(fn);
}

function loop() {
  const meters = getSettings().showMeters;
  for (const e of engine.drainActivity()) {
    if (!meters && e.id !== SONG_ACTIVITY_ID) continue;
    subs.get(e.id)?.forEach((f) => f(e.value));
  }
  frameSubs.forEach((f) => f());
  requestAnimationFrame(loop);
}
requestAnimationFrame(loop);

export function flash(el: HTMLElement | null, color?: string) {
  if (!el) return;
  el.animate(
    [
      { opacity: 1, boxShadow: `0 0 8px ${color ?? 'currentColor'}` },
      { opacity: 0.18, boxShadow: '0 0 0 transparent' },
    ],
    { duration: 220, easing: 'ease-out' },
  );
}
