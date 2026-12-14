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
registerSelfTest();

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <App />
  </StrictMode>,
);
