// Light / dark theme: a data-theme attribute on <html>, remembered in localStorage when available.
const KEY = 'phase.theme';

export function initTheme() {
  let t: string | null = null;
  try {
    t = localStorage.getItem(KEY);
  } catch {
    /* storage unavailable (ephemeral run) */
  }
  document.documentElement.dataset.theme = t === 'light' ? 'light' : 'dark';
}

export function toggleTheme() {
  const next = document.documentElement.dataset.theme === 'light' ? 'dark' : 'light';
  document.documentElement.dataset.theme = next;
  try {
    localStorage.setItem(KEY, next);
  } catch {
    /* ignore */
  }
}
