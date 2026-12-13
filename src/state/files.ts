// File IO: native dialogs in Electron (via preload bridge), browser download/upload fallback.

interface PhaseBridge {
  saveFile(opts: { name: string; data?: ArrayBuffer | string; fromPath?: string; filters: { name: string; extensions: string[] }[] }): Promise<string | null>;
  openFile(opts: { filters: { name: string; extensions: string[] }[] }): Promise<{ path: string; text: string } | null>;
  cpuUsage(): number;
  platform: string;
  reportSelfTest?(result: unknown): Promise<void>;
  setZoom?(factor: number): void;
  ephemeral?: boolean;
  /** native host only: bytes of a finished file export */
  readExport?(path: string): Promise<ArrayBuffer>;
}

declare global {
  interface Window {
    phase?: PhaseBridge;
  }
}

export const bridge = (): PhaseBridge | undefined => window.phase;

export async function saveFile(name: string, data: ArrayBuffer | string, ext: string, label: string): Promise<string | null> {
  const b = bridge();
  if (b) return b.saveFile({ name, data, filters: [{ name: label, extensions: [ext] }] });
  const blob = new Blob([data], { type: ext === 'wav' ? 'audio/wav' : 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 5000);
  return name;
}

export async function openTextFile(ext: string, label: string): Promise<string | null> {
  const b = bridge();
  if (b) return (await b.openFile({ filters: [{ name: label, extensions: [ext] }] }))?.text ?? null;
  return new Promise((resolve) => {
    const input = document.createElement('input');
    input.type = 'file';
    input.accept = `.${ext},application/json`;
    input.onchange = async () => resolve(input.files?.[0] ? await input.files[0].text() : null);
    input.click();
  });
}
