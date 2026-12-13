// Defines window.phase (the same surface Electron's preload exposes) when running inside the JUCE app.
import type { FileFilter } from '../protocol';
import { isJuce } from './juceBridge';
import { getNativeClient } from './NativeEngineClient';

interface SaveOpts {
  name: string;
  data?: ArrayBuffer | string;
  fromPath?: string;
  text?: string;
  filters: FileFilter[];
}

export function installNativeHostBridge(): void {
  if (!isJuce() || typeof window === 'undefined') return;
  const req = <T extends 'host.saveFile' | 'host.openFile'>(cmd: Parameters<ReturnType<typeof getNativeClient>['request']>[0] & { type: T }) =>
    getNativeClient().request(cmd as never) as Promise<unknown>;
  window.phase = {
    platform: 'linux',
    ephemeral: new URLSearchParams(window.location.search).has('ephemeral'),
    async saveFile(opts: SaveOpts): Promise<string | null> {
      const { name, filters } = opts;
      if (opts.fromPath) return (await req({ type: 'host.saveFile', name, filters, fromPath: opts.fromPath })) as string | null;
      const text = opts.text ?? opts.data;
      // The wire protocol carries text only: binary (ArrayBuffer) payloads must be exported via fromPath (native WAV export does).
      if (typeof text !== 'string') throw new Error('Saving binary data is not supported by the native host; export to a file path instead');
      return (await req({ type: 'host.saveFile', name, filters, text })) as string | null;
    },
    async openFile(opts: { filters: FileFilter[] }) {
      return (await req({ type: 'host.openFile', filters: opts.filters })) as { path: string; text: string } | null;
    },
    cpuUsage: () => (getNativeClient().stats().dspLoad ?? 0) * 100,
    setZoom: (f: number) => {
      (document.documentElement.style as CSSStyleDeclaration & { zoom: string }).zoom = String(f);
    },
    async reportSelfTest(result: unknown) {
      await getNativeClient().request({ type: 'host.selftestResult', result });
    },
  } as Window['phase'];
}
