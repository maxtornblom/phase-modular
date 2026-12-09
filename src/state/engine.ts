// Singleton engine bound to the store: every patch change is reconciled into the audio graph.
import { AudioEngine } from '../engine/Engine';
import { store } from './store';

export const engine = new AudioEngine();

let last = store.get().patch;
engine.applyPatch(last);
store.subscribe(() => {
  const p = store.get().patch;
  if (p !== last) {
    last = p;
    engine.applyPatch(p);
  }
});
