// Export (as in Modurand): the mix as a WAV, one WAV per part (stems), or the patterns as MIDI.
import { useState } from 'react';
import { patchToMidi } from '../core/midi';
import { SPECS } from '../core/moduleSpecs';
import { songTotalBars, songTracks } from '../core/song';
import type { ExportSpec } from '../engine-client/protocol';
import { saveExport } from '../engine-client/exportSave';
import { engine } from '../state/engine';
import { saveFile } from '../state/files';
import { getSettings } from '../state/settings';
import { store, usePatch } from '../state/store';

type Kind = 'mix' | 'stems' | 'midi';

export function ExportDialog({ onClose }: { onClose: () => void }) {
  const patch = usePatch((p) => p);
  const songBars = songTotalBars(patch.song);
  const [kind, setKind] = useState<Kind>('mix');
  const [range, setRange] = useState<number | 'song'>(() => {
    const b = getSettings().exportBars;
    return b === 'song' && songBars === 0 ? 16 : b;
  });
  const [progress, setProgress] = useState<string | null>(null);
  const [msg, setMsg] = useState<string | null>(null);
  const busy = progress !== null;
  const bars = range === 'song' ? Math.max(1, songBars) : range;
  const spec: ExportSpec = range === 'song' ? { kind: 'song' } : { kind: 'bars', bars: range };
  const base = `phase-${patch.genre}-${patch.bpm}bpm-${range === 'song' ? 'arrangement' : `${range}bars`}`;
  const tracks = songTracks(patch);

  const run = async () => {
    setMsg(null);
    try {
      if (kind === 'midi') {
        const bytes = patchToMidi(store.get().patch, bars);
        const path = await saveFile(`${base}.mid`, bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer, 'mid', 'MIDI file');
        if (path) setMsg('MIDI saved');
      } else if (kind === 'mix') {
        setProgress('Rendering the mix…');
        const result = await engine.exportAudio(spec, (f) => setProgress(`Rendering the mix… ${Math.round(f * 100)}%`));
        const path = await saveExport(result, `${base}.wav`);
        if (path) setMsg('Mix saved');
      } else {
        // stems: solo each part in turn (not an undo step), render, save, then put the mixer back
        const before = store.get().patch.mixer;
        let saved = 0;
        try {
          for (const [i, t] of tracks.entries()) {
            const name = SPECS[t.type].label;
            store.updatePatch((p) => ({ ...p, mixer: { off: [], solo: [t.id] } }), { history: false });
            setProgress(`Stem ${i + 1}/${tracks.length}: ${name}…`);
            const result = await engine.exportAudio(spec, (f) => setProgress(`Stem ${i + 1}/${tracks.length}: ${name}… ${Math.round(f * 100)}%`));
            if (await saveExport(result, `${base}-${i + 1}-${name.toLowerCase().replace(/\s+/g, '-')}.wav`)) saved++;
          }
        } finally {
          store.updatePatch((p) => ({ ...p, mixer: before }), { history: false });
        }
        setMsg(`${saved} stem${saved === 1 ? '' : 's'} saved`);
      }
    } catch (e) {
      setMsg((e as Error).message);
    } finally {
      setProgress(null);
    }
  };

  return (
    <div className="welcome-backdrop" onPointerDown={(e) => e.target === e.currentTarget && !busy && onClose()}>
      <div className="export-dialog" role="dialog" aria-label="Export">
        <header className="welcome-head">
          <b>Export</b>
          <button className="welcome-x" onClick={onClose} disabled={busy} aria-label="Close">
            ×
          </button>
        </header>
        <div className="export-kinds" role="radiogroup">
          {(
            [
              ['mix', 'Mix', 'One stereo WAV through the master'],
              ['stems', 'Part stems', `One WAV per part (${tracks.length})`],
              ['midi', 'MIDI', 'One track per part, drums on channel 10'],
            ] as const
          ).map(([k, label, sub]) => (
            <button key={k} role="radio" aria-checked={kind === k} className={`wa${kind === k ? ' on' : ''}`} onClick={() => setKind(k)} disabled={busy}>
              <span>
                <b>{label}</b>
                <small>{sub}</small>
              </span>
            </button>
          ))}
        </div>
        <label className="export-range">
          <span>Range</span>
          <select value={range} onChange={(e) => setRange(e.target.value === 'song' ? 'song' : Number(e.target.value))} disabled={busy}>
            {[4, 8, 16, 32, 64].map((b) => (
              <option key={b} value={b}>
                {b} bars
              </option>
            ))}
            {songBars > 0 && <option value="song">Whole song ({songBars} bars)</option>}
          </select>
        </label>
        {kind === 'midi' && <p className="muted">MIDI holds every step the patterns play; the live random extras are left out.</p>}
        {kind === 'stems' && <p className="muted">Stems leave out the other parts but go through the master; you choose where each one is saved.</p>}
        <footer className="welcome-foot">
          <span className="export-status">{progress ?? msg ?? ''}</span>
          {busy && kind !== 'midi' ? (
            <button className="wa-continue" onClick={() => engine.cancelExport()}>
              Cancel
            </button>
          ) : (
            <button className="wa-continue primary" onClick={run} disabled={kind === 'stems' && tracks.length === 0}>
              Export
            </button>
          )}
        </footer>
      </div>
    </div>
  );
}
