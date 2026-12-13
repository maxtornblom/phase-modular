// Singleton EngineClient bound to the store: every patch change is sent to the engine (the Patch object, unchanged).
import { createEngineClient } from '../engine-client/createEngineClient';
import { store } from './store';

export const engine = createEngineClient();

let last = store.get().patch;
engine.setPatch(last);
store.subscribe(() => {
  const p = store.get().patch;
  if (p !== last) {
    last = p;
    engine.setPatch(p);
  }
});
