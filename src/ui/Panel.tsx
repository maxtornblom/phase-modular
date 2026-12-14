import type { ReactNode } from 'react';
import { hidePanel, type PanelId } from './layout';

const TITLE: Record<PanelId, string> = { racks: 'RACK', mixer: 'MIXER', arrange: 'ARRANGE' };

/** One stacked panel: a slim header (title, close) over its content. */
export function Panel({ id, grow = 1, bare, children }: { id: PanelId; grow?: number; bare?: boolean; children: ReactNode }) {
  return (
    <section className={`panel panel-${id}`} style={{ flexGrow: grow }}>
      {!bare && (
        <header className="panel-head">
          <span className="panel-title">{TITLE[id]}</span>
          <button className="panel-x" onClick={() => hidePanel(id)} title="Hide this panel" aria-label={`Hide ${TITLE[id]}`}>
            ×
          </button>
        </header>
      )}
      <div className="panel-body">{children}</div>
    </section>
  );
}
