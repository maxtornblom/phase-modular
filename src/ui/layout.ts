// Which panels are on screen (Racks / Mixer / Arrange) and whether the side bar is open. UI-only state.
import { useSyncExternalStore } from 'react';

export type PanelId = 'racks' | 'mixer' | 'arrange';
export const PANEL_ORDER: PanelId[] = ['racks', 'mixer', 'arrange'];

interface Layout {
  panels: PanelId[];
  sidebar: boolean;
}

let state: Layout = { panels: ['racks'], sidebar: true };
const listeners = new Set<() => void>();
const set = (next: Layout) => {
  state = next;
  listeners.forEach((l) => l());
};

export const getLayout = (): Layout => state;
export const useLayout = (): Layout => useSyncExternalStore((l) => (listeners.add(l), () => listeners.delete(l)), () => state);

/** Show only `id`, or with `add` toggle it next to the panels already shown (Shift / Ctrl+click, Ctrl+Shift+1..3). */
export function showPanel(id: PanelId, add = false) {
  if (!add) return set({ ...state, panels: [id] });
  const on = state.panels.includes(id);
  const panels = PANEL_ORDER.filter((p) => (p === id ? !on : state.panels.includes(p)));
  set({ ...state, panels: panels.length ? panels : [id] });
}

export function hidePanel(id: PanelId) {
  const panels = state.panels.filter((p) => p !== id);
  set({ ...state, panels: panels.length ? panels : ['racks'] });
}

/** Tab: flip between Racks and Mixer. */
export function cyclePanels() {
  showPanel(state.panels.length === 1 && state.panels[0] === 'mixer' ? 'racks' : 'mixer');
}

export function toggleSidebar() {
  set({ ...state, sidebar: !state.sidebar });
}
