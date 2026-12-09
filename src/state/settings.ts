// App settings store, persisted to localStorage (sync writes survive beforeunload; library.ts uses it too).
import { useSyncExternalStore } from 'react';
import { DEFAULT_SETTINGS, normalizeSettings, type AppSettings } from '../core/settings';

export const SETTINGS_KEY = 'phase.settings.v1';

let current: AppSettings = { ...DEFAULT_SETTINGS };
let ephemeralMode = false;
const listeners = new Set<() => void>();

/** Ephemeral: keep defaults in memory and never read or write storage (selftest, screenshots). */
export function initSettings(opts: { ephemeral?: boolean } = {}) {
  ephemeralMode = !!opts.ephemeral;
  if (ephemeralMode) {
    current = { ...DEFAULT_SETTINGS };
  } else {
    let raw: unknown;
    try {
      const txt = localStorage.getItem(SETTINGS_KEY);
      raw = txt ? JSON.parse(txt) : undefined;
    } catch {
      raw = undefined;
    }
    current = normalizeSettings(raw);
  }
  listeners.forEach((l) => l());
}

export function isEphemeral(): boolean {
  return ephemeralMode;
}

export function getSettings(): AppSettings {
  return current;
}

export function setSettings(partial: Partial<AppSettings>) {
  current = normalizeSettings({ ...current, ...partial });
  if (!ephemeralMode) {
    try {
      localStorage.setItem(SETTINGS_KEY, JSON.stringify(current));
    } catch {
      /* storage unavailable or full */
    }
  }
  listeners.forEach((l) => l());
}

export function resetSettings() {
  setSettings({ ...DEFAULT_SETTINGS });
}

export function subscribeSettings(fn: () => void): () => void {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

export function useSettings<T>(sel: (s: AppSettings) => T): T {
  return useSyncExternalStore(subscribeSettings, () => sel(current));
}
