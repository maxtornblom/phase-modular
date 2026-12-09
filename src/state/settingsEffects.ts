// Applies settings to the engine and document, now and on every change.
import { LOOKAHEAD_SECONDS } from '../core/settings';
import { engine } from './engine';
import { getSettings, subscribeSettings } from './settings';

function apply() {
  const s = getSettings();
  try {
    engine.setOutputLevel(s.outputLevel);
    engine.setLookahead(LOOKAHEAD_SECONDS[s.lookahead]);
  } catch {
    /* engine not ready */
  }
  try {
    window.phase?.setZoom?.(s.uiScale);
  } catch {
    /* not in desktop app */
  }
  document.documentElement.classList.toggle('no-meters', !s.showMeters);
}

export function startSettingsEffects(): () => void {
  apply();
  return subscribeSettings(apply);
}
