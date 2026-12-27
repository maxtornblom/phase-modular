// Style manager: hide styles, make your own (a built-in one with another name and ranges), import and export them.
import { applyStyleConfig, allGenres, BUILTIN_GENRES, byLabel, normalizeStyleConfig, type CustomStyle, type StyleConfig } from '../core/genres';

const KEY = 'phase.styles.v1';
let config: StyleConfig = { hidden: [], custom: [] };

export function initStyles() {
  try {
    config = normalizeStyleConfig(JSON.parse(localStorage.getItem(KEY) ?? '{}'));
  } catch {
    config = { hidden: [], custom: [] };
  }
  applyStyleConfig(config);
}

function save(next: StyleConfig) {
  config = normalizeStyleConfig(next);
  applyStyleConfig(config);
  try {
    localStorage.setItem(KEY, JSON.stringify(config));
  } catch {
    /* storage unavailable */
  }
}

/** Every style with what the manager needs: whether it is shown, and whether it is the user's own. */
export const styleList = () => byLabel(allGenres()).map((g) => ({ id: g.id, label: g.label, hidden: config.hidden.indexOf(g.id) >= 0, custom: config.custom.some((c) => c.id === g.id), base: config.custom.find((c) => c.id === g.id)?.base ?? g.id, bpm: g.bpm, swing: g.swing, density: g.density }));

export function setStyleHidden(id: string, hidden: boolean) {
  const rest = config.hidden.filter((h) => h !== id);
  save({ ...config, hidden: hidden ? [...rest, id] : rest });
}

/** Make or change (same id) a custom style. */
export function saveCustomStyle(style: Partial<CustomStyle> & { label: string; base: string }) {
  const id = style.id ?? `custom-${Date.now().toString(36)}`;
  const base = BUILTIN_GENRES.find((b) => b.id === style.base) ?? BUILTIN_GENRES[0];
  const entry: CustomStyle = { id, label: style.label, base: base.id, bpm: style.bpm ?? base.bpm, swing: style.swing ?? base.swing, groove: style.groove ?? base.groove, density: style.density ?? base.density };
  save({ ...config, custom: [...config.custom.filter((c) => c.id !== id), entry] });
  return id;
}

export function removeCustomStyle(id: string) {
  save({ hidden: config.hidden.filter((h) => h !== id), custom: config.custom.filter((c) => c.id !== id) });
}

export const exportStyles = (): string => JSON.stringify({ phaseStyles: 1, ...config }, null, 2);

/** Adds the custom styles and hidden list of an exported file; returns how many custom styles came in. */
export function importStyles(text: string): number {
  const incoming = normalizeStyleConfig(JSON.parse(text));
  const ids = new Set(config.custom.map((c) => c.id));
  const fresh = incoming.custom.filter((c) => !ids.has(c.id));
  save({ hidden: [...new Set([...config.hidden, ...incoming.hidden])], custom: [...config.custom, ...fresh] });
  return fresh.length;
}
