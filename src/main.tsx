import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { App } from './App';
import { createEmptyPatch } from './core/patch';
import { installNativeHostBridge } from './engine-client/native/hostBridge';
import { registerSelfTest } from './selftest';
import { requestFit } from './state/actions';
import { restoreAutosave, startAutosave } from './state/autosave';
import { getSettings, initSettings } from './state/settings';
import { startSettingsEffects } from './state/settingsEffects';
import { store } from './state/store';
import './styles.css';

installNativeHostBridge();
initSettings({ ephemeral: !!window.phase?.ephemeral });
import { initTheme } from './ui/theme';
initTheme();
const restored = getSettings().autosave ? restoreAutosave() : null;
if (restored) {
  store.set({ patch: restored, selected: null });
  requestFit();
} else {
  store.set({ patch: { ...createEmptyPatch(), genre: getSettings().startupGenre } });
}
startAutosave();
startSettingsEffects();

// A desktop app, not a web page: no browser context menu ("Inspect", "Back", ...), no text selection or dragging
// of UI chrome. Text fields keep their normal behaviour.
const isField = (t: EventTarget | null) => t instanceof HTMLElement && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.isContentEditable);
window.addEventListener('contextmenu', (e) => {
  if (!isField(e.target)) e.preventDefault();
});
window.addEventListener('selectstart', (e) => {
  if (!isField(e.target)) e.preventDefault();
});
window.addEventListener('dragstart', (e) => {
  if (!(e.target instanceof HTMLElement && e.target.draggable)) e.preventDefault(); // module browser items opt in with draggable
});
window.addEventListener('keydown', (e) => {
  const k = e.key.toLowerCase();
  if (e.key === 'F12' || ((e.ctrlKey || e.metaKey) && e.shiftKey && (k === 'i' || k === 'j' || k === 'c')) || (e.ctrlKey && k === 'u')) e.preventDefault();
});
registerSelfTest();

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <App />
  </StrictMode>,
);
