import { useEffect } from 'react';
import { parsePatch, serializePatch } from './core/patch';
import { duplicateModule, loadPatch, randomizeAll, removeModule } from './state/actions';
import { openTextFile, saveFile } from './state/files';
import { store } from './state/store';
import { BottomBar } from './ui/BottomBar';
import { Sidebar } from './ui/Sidebar';
import { TopBar, useTransport } from './ui/TopBar';
import { Workspace } from './ui/workspace/Workspace';

const isTyping = (e: KeyboardEvent) => {
  const t = e.target as HTMLElement;
  return t.tagName === 'INPUT' || t.tagName === 'SELECT' || t.tagName === 'TEXTAREA';
};

export function App() {
  const transport = useTransport();

  useEffect(() => {
    const onKey = async (e: KeyboardEvent) => {
      if (isTyping(e)) return;
      const sel = store.get().selected;
      const mod = e.ctrlKey || e.metaKey;
      if (e.code === 'Space') {
        e.preventDefault();
        (document.activeElement as HTMLElement | null)?.blur?.(); // don't also re-click a focused button
        transport.toggle();
      } else if ((e.key === 'Delete' || e.key === 'Backspace') && sel) {
        removeModule(sel);
      } else if (mod && e.key.toLowerCase() === 'd' && sel) {
        e.preventDefault();
        duplicateModule(sel);
      } else if (mod && e.key.toLowerCase() === 's') {
        e.preventDefault();
        const p = store.get().patch;
        await saveFile(`phase-${p.genre}-${p.bpm}bpm.phase.json`, serializePatch(p), 'json', 'PHASE patch');
      } else if (mod && e.key.toLowerCase() === 'o') {
        e.preventDefault();
        const text = await openTextFile('json', 'PHASE patch');
        if (text) loadPatch(parsePatch(text));
      } else if (!mod && e.key.toLowerCase() === 'r') {
        randomizeAll();
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  });

  return (
    <div className="app">
      <TopBar transport={transport} />
      <Sidebar />
      <Workspace />
      <BottomBar />
    </div>
  );
}
