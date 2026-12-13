// Thin wrapper over window.__JUCE__.backend (the raw JUCE web-view bridge; no JUCE JS library is bundled).
import { BRIDGE_CMD_EVENT, BRIDGE_EVT_EVENT } from '../protocol';
import type { CommandEnvelope, EngineEvent } from '../protocol';

export interface JuceBackend {
  emitEvent(name: string, payload: unknown): void;
  addEventListener(name: string, fn: (payload: unknown) => void): unknown;
  removeEventListener?(token: unknown): void;
}

export function getBackend(): JuceBackend | undefined {
  return typeof window !== 'undefined' ? (window.__JUCE__?.backend as JuceBackend | undefined) : undefined;
}

export const isJuce = (): boolean => !!getBackend();

export function send(env: CommandEnvelope): void {
  const b = getBackend();
  if (!b) throw new Error('JUCE backend not available');
  b.emitEvent(BRIDGE_CMD_EVENT, JSON.stringify(env));
}

/** Subscribes to native events (payload is a JSON string). Returns an unsubscribe function. */
export function subscribe(fn: (e: EngineEvent) => void): () => void {
  const b = getBackend();
  if (!b) throw new Error('JUCE backend not available');
  let live = true;
  const token = b.addEventListener(BRIDGE_EVT_EVENT, (payload) => {
    if (!live) return;
    try {
      fn((typeof payload === 'string' ? JSON.parse(payload) : payload) as EngineEvent);
    } catch (err) {
      console.error('[phase] bad native event', err);
    }
  });
  return () => {
    live = false;
    try {
      b.removeEventListener?.(token);
    } catch {
      /* ignore */
    }
  };
}
