import { Icon, type IconName } from './Icon';
import { showPanel, toggleSidebar, useLayout, type PanelId } from './layout';

const ITEMS: { id: PanelId; icon: IconName; label: string; key: string }[] = [
  { id: 'racks', icon: 'racks', label: 'Racks', key: '1' },
  { id: 'mixer', icon: 'mixer', label: 'Mixer', key: '2' },
  { id: 'arrange', icon: 'arrange', label: 'Arrange', key: '3' },
];

/** Vertical icon rail: pick the panel(s) to show. Shift / Ctrl+click shows one next to the others. */
export function Rail({ onOpenSettings }: { onOpenSettings: () => void }) {
  const { panels, sidebar } = useLayout();
  return (
    <nav className="rail" aria-label="Panels">
      <button className={`rail-btn${sidebar ? ' on' : ''}`} onClick={toggleSidebar} title="Side bar: modules and presets (Ctrl+\)" aria-pressed={sidebar}>
        <Icon name="sidebar" size={20} />
      </button>
      <div className="rail-sep" />
      {ITEMS.map((it) => (
        <button key={it.id} className={`rail-btn${panels.includes(it.id) ? ' on' : ''}`} onClick={(e) => showPanel(it.id, e.shiftKey || e.ctrlKey || e.metaKey)} title={`${it.label} (Ctrl+${it.key}; Shift adds it next to the others)`} aria-pressed={panels.includes(it.id)}>
          <Icon name={it.icon} size={20} />
        </button>
      ))}
      <div className="rail-spacer" />
      <button className="rail-btn" onClick={onOpenSettings} title="Settings" aria-label="Settings">
        <Icon name="settings" size={20} />
      </button>
    </nav>
  );
}
