import { useEffect, useState } from 'react';
import { parsePatch, serializePatch } from './core/patch';
import { duplicateModule, loadPatch, randomKnobs, randomizeAll, redo, removeModule, undo, variation } from './state/actions';
import { openTextFile, saveFile } from './state/files';
import { store } from './state/store';
import { BottomBar } from './ui/BottomBar';
import { Composer } from './ui/composer/Composer';
import { Mixer } from './ui/mixer/Mixer';
import { ContextMenu } from './ui/ContextMenu';
import { Welcome, welcomeAtStartup } from './ui/Welcome';
import { ExportDialog } from './ui/ExportDialog';
import { isEphemeral } from './state/settings';
import { Panel } from './ui/Panel';
import { Rail } from './ui/Rail';
import { cyclePanels, hidePanel, showPanel, toggleSidebar, useLayout } from './ui/layout';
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
  const { panels, sidebar } = useLayout();
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [exportOpen, setExportOpen] = useState(false);
  const [welcome, setWelcome] = useState(() => !isEphemeral() && welcomeAtStartup());

  useEffect(() => {
    const onKey = async (e: KeyboardEvent) => {
      if (isTyping(e)) return;
      if (settingsOpen && e.code !== 'Space') return;
      const sel = store.get().selected;
      const mod = e.ctrlKey || e.metaKey;
      const digit = e.code.startsWith('Digit') ? e.code[5] : '';
      if (mod && '123'.includes(digit) && digit) {
        e.preventDefault();
        showPanel((['racks', 'mixer', 'arrange'] as const)[Number(digit) - 1], e.shiftKey);
      } else if (mod && e.key === '\\') {
        e.preventDefault();
        toggleSidebar();
      } else if (e.key === 'Tab' && !mod) {
        e.preventDefault();
        cyclePanels();
      } else if (e.code === 'Space') {
        e.preventDefault();
        (document.activeElement as HTMLElement | null)?.blur?.(); // don't also re-click a focused button
        transport.toggle(e.shiftKey);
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
      <TopBar transport={transport} composerOpen={panels.includes('arrange')} onToggleComposer={() => showPanel('arrange', true)} onOpenSettings={() => setSettingsOpen(true)} onOpenWelcome={() => setWelcome(true)} onOpenExport={() => setExportOpen(true)} />
      <div className="app-body">
        <Rail onOpenSettings={() => setSettingsOpen(true)} />
        {sidebar && <Sidebar />}
        <main className="panels">
          {panels.includes('racks') && (
            <Panel id="racks" grow={2} bare>
              <Workspace />
            </Panel>
          )}
          {panels.includes('mixer') && (
            <Panel id="mixer">
              <Mixer />
            </Panel>
          )}
          {panels.includes('arrange') && (
            <Panel id="arrange">
              <Composer onClose={() => hidePanel('arrange')} />
            </Panel>
          )}
        </main>
      </div>
      <BottomBar />
      {settingsOpen && <SettingsModal onClose={() => setSettingsOpen(false)} />}
      {exportOpen && <ExportDialog onClose={() => setExportOpen(false)} />}
      {welcome && <Welcome onClose={() => setWelcome(false)} />}
      <ContextMenu />
    </div>
  );
}
