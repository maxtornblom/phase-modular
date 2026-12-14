// Light / dark theme: a data-theme attribute on <html>, remembered in localStorage when available.
import { useSyncExternalStore } from 'react';

export type Theme = 'light' | 'dark';
const KEY = 'phase.theme';
const listeners = new Set<() => void>();

export const getTheme = (): Theme => (document.documentElement.dataset.theme === 'dark' ? 'dark' : 'light');
export const useTheme = (): Theme => useSyncExternalStore((l) => (listeners.add(l), () => listeners.delete(l)), getTheme);

export function setTheme(t: Theme) {
  document.documentElement.dataset.theme = t;
  try {
    localStorage.setItem(KEY, t);
  } catch {
    /* storage unavailable (ephemeral run) */
  }
  listeners.forEach((l) => l());
}

export function initTheme() {
  let t: string | null = null;
  try {
    t = localStorage.getItem(KEY);
  } catch {
    /* storage unavailable (ephemeral run) */
  }
  document.documentElement.dataset.theme = t === 'dark' ? 'dark' : 'light';
}

export const toggleTheme = () => setTheme(getTheme() === 'dark' ? 'light' : 'dark');
