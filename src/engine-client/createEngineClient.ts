// Picks the engine for this host: the JUCE-backed client inside the native app, Web Audio everywhere else.
import { WebAudioEngineClient } from '../engine/WebAudioEngineClient';
import type { EngineClient } from './EngineClient';
import * as nativeModule from './native/NativeEngineClient';

declare global {
  interface Window {
    __JUCE__?: { backend?: unknown };
  }
}

export function createEngineClient(): EngineClient {
  if (typeof window !== 'undefined' && window.__JUCE__?.backend) {
    // Namespace import + runtime lookup: until the native client is implemented the module has no runtime export,
    // and the Electron/browser path never reaches this branch.
    const Native = (nativeModule as unknown as { NativeEngineClient?: new () => EngineClient }).NativeEngineClient;
    if (!Native) throw new Error('Running under JUCE but NativeEngineClient is not implemented in this build');
    return new Native();
  }
  return new WebAudioEngineClient();
}
