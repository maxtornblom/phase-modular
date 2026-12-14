// "Go to source": show the rack, select the module and centre it on screen.
import { SPECS } from '../core/moduleSpecs';
import { select, setView } from '../state/actions';
import { store } from '../state/store';
import { getLayout, showPanel } from './layout';

export function goToSource(id: string) {
  const m = store.get().patch.modules.find((x) => x.id === id);
  if (!m) return;
  if (!getLayout().panels.includes('racks')) showPanel('racks', true);
  select(id);
  // after the rack panel has (re)rendered, centre the module in it
  requestAnimationFrame(() => {
    const el = document.querySelector('.workspace');
    if (!el) return;
    const r = el.getBoundingClientRect();
    const zoom = Math.max(store.get().patch.view.zoom, 0.8);
    const w = SPECS[m.type].width;
    setView({ zoom, x: r.width / 2 - (m.x + w / 2) * zoom, y: r.height / 2 - (m.y + 140) * zoom });
  });
}
