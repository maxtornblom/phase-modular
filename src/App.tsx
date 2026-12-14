import { useEffect, useState } from 'react';
import { parsePatch, serializePatch } from './core/patch';
import { duplicateModule, loadPatch, randomKnobs, randomizeAll, redo, removeModule, undo, variation } from './state/actions';
import { openTextFile, saveFile } from './state/files';
import { store } from './state/store';
import { BottomBar } from './ui/BottomBar';
import { Composer } from './ui/composer/Composer';
import { SettingsModal } from './ui/settings/SettingsModal';
import { Sidebar } from './ui/Sidebar';
import { TopBar, useTransport } from './ui/TopBar';
import { Workspace } from './ui/workspace/Workspace';

const isTyping = (e: KeyboardEvent) => {
  const t = e.target as HTMLElement;
  return t.tagName === 'INPUT' || t.tagName === 'SELECT' || t.tagName === 'TEXTAREA';
};

export function App() {
  const transport = useTransport();
  const [composerOpen, setComposerOpen] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);

  useEffect(() => {
    const onKey = async (e: KeyboardEvent) => {
      if (isTyping(e)) return;
      if (settingsOpen && e.code !== 'Space') return;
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
      } else if (mod && e.key.toLowerCase() === 'z') {
        e.preventDefault();
        if (e.shiftKey) redo();
        else undo();
      } else if (mod && e.key.toLowerCase() === 'y') {
        e.preventDefault();
        redo();
      } else if (!mod && e.key.toLowerCase() === 'r') {
        randomizeAll();
      } else if (!mod && e.key.toLowerCase() === 'n') {
        variation();
      } else if (!mod && e.key.toLowerCase() === 'k') {
        randomKnobs();
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  });

  return (
    <div className="app">
      <TopBar transport={transport} composerOpen={composerOpen} onToggleComposer={() => setComposerOpen((x) => !x)} onOpenSettings={() => setSettingsOpen(true)} />
      <Sidebar />
      <Workspace />
      {composerOpen && <Composer onClose={() => setComposerOpen(false)} />}
      <BottomBar />
      {settingsOpen && <SettingsModal onClose={() => setSettingsOpen(false)} />}
    </div>
  );
}
