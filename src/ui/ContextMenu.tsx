// App-wide right-click menu (the browser's own menu is switched off in main.tsx).
import { useEffect, useRef, useSyncExternalStore } from 'react';

export interface MenuItem {
  label: string;
  onClick?: () => void;
  disabled?: boolean;
  danger?: boolean;
  checked?: boolean;
  /** shortcut hint shown on the right */
  hint?: string;
}
export type MenuEntry = MenuItem | 'sep' | { heading: string };

let menu: { x: number; y: number; items: MenuEntry[] } | null = null;
const listeners = new Set<() => void>();
const emit = () => listeners.forEach((l) => l());

export function openMenu(e: { clientX: number; clientY: number; preventDefault(): void; stopPropagation(): void }, items: MenuEntry[]) {
  e.preventDefault();
  e.stopPropagation();
  menu = { x: e.clientX, y: e.clientY, items };
  emit();
}

export function closeMenu() {
  if (!menu) return;
  menu = null;
  emit();
}

export function ContextMenu() {
  const m = useSyncExternalStore((l) => (listeners.add(l), () => listeners.delete(l)), () => menu);
  const ref = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (!m) return;
    const down = (e: PointerEvent) => {
      if (!ref.current?.contains(e.target as Node)) closeMenu();
    };
    const key = (e: KeyboardEvent) => {
      if (e.key === 'Escape') {
        e.stopImmediatePropagation();
        closeMenu();
      }
    };
    window.addEventListener('pointerdown', down, true);
    window.addEventListener('keydown', key, true);
    window.addEventListener('blur', closeMenu);
    return () => {
      window.removeEventListener('pointerdown', down, true);
      window.removeEventListener('keydown', key, true);
      window.removeEventListener('blur', closeMenu);
    };
  }, [m]);

  // keep the menu on screen
  useEffect(() => {
    const el = ref.current;
    if (!el || !m) return;
    const r = el.getBoundingClientRect();
    el.style.left = `${Math.max(4, Math.min(m.x, window.innerWidth - r.width - 4))}px`;
    el.style.top = `${Math.max(4, Math.min(m.y, window.innerHeight - r.height - 4))}px`;
  }, [m]);

  if (!m) return null;
  return (
    <div ref={ref} className="ctx-menu" role="menu" style={{ left: m.x, top: m.y }}>
      {m.items.map((it, i) =>
        it === 'sep' ? (
          <div key={i} className="ctx-sep" />
        ) : 'heading' in it ? (
          <div key={i} className="ctx-heading">
            {it.heading}
          </div>
        ) : (
          <button
            key={i}
            role="menuitem"
            className={`ctx-item${it.danger ? ' danger' : ''}`}
            disabled={it.disabled}
            onClick={() => {
              closeMenu();
              it.onClick?.();
            }}
          >
            <span className="ctx-check">{it.checked ? '✓' : ''}</span>
            <span className="ctx-label">{it.label}</span>
            {it.hint && <span className="ctx-hint">{it.hint}</span>}
          </button>
        ),
      )}
    </div>
  );
}
