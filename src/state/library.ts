// User preset library persisted in localStorage.
import { parsePatch, serializePatch } from '../core/patch';
import type { Patch } from '../core/types';

const KEY = 'phase.library.v1';

export interface LibraryEntry {
  name: string;
  json: string;
}

export function listPresets(): LibraryEntry[] {
  try {
    const raw = JSON.parse(localStorage.getItem(KEY) ?? '[]') as LibraryEntry[];
    return Array.isArray(raw) ? raw.filter((e) => typeof e.name === 'string' && typeof e.json === 'string') : [];
  } catch {
    return [];
  }
}

export function savePreset(name: string, patch: Patch): LibraryEntry[] {
  const list = listPresets().filter((e) => e.name !== name);
  list.unshift({ name, json: serializePatch(patch) });
  localStorage.setItem(KEY, JSON.stringify(list));
  return list;
}

export function deletePreset(name: string): LibraryEntry[] {
  const list = listPresets().filter((e) => e.name !== name);
  localStorage.setItem(KEY, JSON.stringify(list));
  return list;
}

export function loadPreset(e: LibraryEntry): Patch {
  return parsePatch(e.json);
}
