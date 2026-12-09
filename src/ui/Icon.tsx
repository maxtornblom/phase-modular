// Tiny inline stroke icon set (no external assets).
const PATHS = {
  play: 'M7 5l12 7-12 7z',
  stop: 'M6 6h12v12H6z',
  dice: 'M5 5h14v14H5z M9 9h.01 M15 15h.01 M15 9h.01 M9 15h.01',
  lock: 'M7 11V8a5 5 0 0110 0v3 M5 11h14v9H5z',
  unlock: 'M7 11V8a5 5 0 019.6-1.9 M5 11h14v9H5z',
  copy: 'M9 9h10v10H9z M5 15V5h10',
  x: 'M6 6l12 12 M18 6L6 18',
  pattern: 'M4 17h3v-6H4z M10.5 17h3V7h-3z M17 17h3v-9h-3z',
  save: 'M5 4h11l3 3v13H5z M8 4v5h7V4 M8 20v-6h8v6',
  open: 'M3 7h6l2 2h10v10H3z',
  file: 'M6 3h8l4 4v14H6z M14 3v4h4',
  wave: 'M3 12h3l3-7 4 14 3-9 2 2h3',
  plus: 'M12 5v14 M5 12h14',
  fit: 'M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5',
  settings: 'M4 7h9 M17 7h3 M4 17h3 M11 17h9 M13 5v4h4V5z M7 15v4h4v-4z',
  trash: 'M5 7h14 M9 7V4h6v3 M7 7l1 13h8l1-13',
} as const;

export type IconName = keyof typeof PATHS;

export function Icon({ name, size = 14 }: { name: IconName; size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={2} strokeLinecap="round" strokeLinejoin="round" aria-hidden>
      <path d={PATHS[name]} fill={name === 'play' || name === 'stop' ? 'currentColor' : 'none'} />
    </svg>
  );
}
