// Notes (comments) pinned on a rack canvas. They never reach the engine.
import { newId } from '../core/patch';
import { getRackView } from '../ui/rackView';
import { store } from './store';

const here = () => (getRackView() === 'main' ? undefined : getRackView());

export function addNote(x: number, y: number, text = ''): string {
  const id = newId('note');
  const rack = here();
  store.updatePatch((p) => ({ ...p, notes: [...(p.notes ?? []), { id, x: Math.round(x), y: Math.round(y), text, ...(rack ? { rack } : {}) }] }));
  return id;
}

export function setNoteText(id: string, text: string) {
  store.updatePatch((p) => ({ ...p, notes: (p.notes ?? []).map((n) => (n.id === id ? { ...n, text: text.slice(0, 500) } : n)) }), { coalesce: `note:${id}` });
}

export function moveNote(id: string, x: number, y: number) {
  store.updatePatch((p) => ({ ...p, notes: (p.notes ?? []).map((n) => (n.id === id ? { ...n, x: Math.round(x), y: Math.round(y) } : n)) }), { coalesce: `notemove:${id}` });
}

export function removeNote(id: string) {
  store.updatePatch((p) => {
    const notes = (p.notes ?? []).filter((n) => n.id !== id);
    const { notes: _old, ...rest } = p;
    return notes.length ? { ...p, notes } : rest;
  });
}
