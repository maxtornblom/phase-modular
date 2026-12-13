// Saves an ExportResult: in-memory WAV via the normal save dialog, native file results via the host (copy from path).
import { bridge, saveFile } from '../state/files';
import type { ExportResult } from './protocol';

type FileBridge = { saveFile(opts: { name: string; fromPath: string; filters: { name: string; extensions: string[] }[] }): Promise<string | null> };

export async function saveExport(result: ExportResult, name: string): Promise<string | null> {
  const d = result.data;
  if (d.kind === 'memory') return saveFile(name, d.wav, 'wav', 'WAV audio');
  const b = bridge() as unknown as FileBridge | undefined;
  if (!b) throw new Error('Saving a rendered export needs the desktop host');
  return b.saveFile({ name, fromPath: d.path, filters: [{ name: 'WAV audio', extensions: ['wav'] }] });
}

/** Bytes of an in-memory export (self-test and web only). */
export function readExportBytes(result: ExportResult): ArrayBuffer {
  if (result.data.kind !== 'memory') throw new Error('export result is a file on the host, not in memory');
  return result.data.wav;
}

export { parseWavHeader } from '../engine/wav';
