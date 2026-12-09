// Debounced patch autosave to localStorage, restored on launch.
import { parsePatch, serializePatch } from '../core/patch';
import type { Patch } from '../core/types';
import { getSettings, isEphemeral } from './settings';
import { store } from './store';

export const AUTOSAVE_KEY = 'phase.autosave.v1';

export function restoreAutosave(): Patch | null {
  try {
    const txt = localStorage.getItem(AUTOSAVE_KEY);
    return txt ? parsePatch(txt) : null;
  } catch {
    return null;
  }
}

export function startAutosave(): () => void {
  let last: Patch = store.get().patch;
  let dirty = false;
  let timer: ReturnType<typeof setTimeout> | undefined;

  const enabled = () => getSettings().autosave && !isEphemeral();
  const flush = () => {
    if (timer) clearTimeout(timer);
    timer = undefined;
    if (!dirty || !enabled()) return;
    dirty = false;
    try {
      localStorage.setItem(AUTOSAVE_KEY, serializePatch(store.get().patch));
    } catch {
      /* storage unavailable or full */
    }
  };
  const unsub = store.subscribe(() => {
    const p = store.get().patch;
    if (p === last) return;
    last = p;
    if (!enabled()) return;
    dirty = true;
    if (timer) clearTimeout(timer);
    timer = setTimeout(flush, 1500);
  });
  window.addEventListener('beforeunload', flush);
  return () => {
    unsub();
    window.removeEventListener('beforeunload', flush);
    if (timer) clearTimeout(timer);
  };
}
