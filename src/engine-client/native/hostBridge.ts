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

function toBase64(buf: ArrayBuffer): string {
  const bytes = new Uint8Array(buf);
  let bin = '';
  for (let i = 0; i < bytes.length; i += 0x8000) bin += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(bin);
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
      if (typeof text !== 'string') {
        if (!(text instanceof ArrayBuffer)) throw new Error('host.saveFile needs text, data or fromPath');
        return (await req({ type: 'host.saveFile', name, filters, dataBase64: toBase64(text) })) as string | null;
      }
      return (await req({ type: 'host.saveFile', name, filters, text })) as string | null;
    },
    async readExport(path: string): Promise<ArrayBuffer> {
      const b64 = (await req({ type: 'host.readExport', path } as never)) as string;
      const bin = atob(b64);
      const bytes = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
      return bytes.buffer;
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
