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
  racks: 'M4 5h7v6H4z M13 5h7v6h-7z M4 13h7v6H4z M13 13h7v6h-7z',
  mixer: 'M6 4v16 M12 4v16 M18 4v16 M4 9h4 M10 15h4 M16 8h4',
  arrange: 'M4 6h10 M4 12h16 M4 18h7 M16 18h4',
  sidebar: 'M4 5h16v14H4z M9 5v14',
  record: 'M12 7a5 5 0 100 10 5 5 0 000-10z',
  download: 'M12 4v11 M7 11l5 5 5-5 M5 20h14',
  sun: 'M12 8a4 4 0 100 8 4 4 0 000-8z M12 2v2 M12 20v2 M2 12h2 M20 12h2 M5 5l1.5 1.5 M17.5 17.5L19 19 M5 19l1.5-1.5 M17.5 6.5L19 5',
  moon: 'M20 14.5A8 8 0 019.5 4 8 8 0 1020 14.5z',
  shuffle: 'M4 7h3c5 0 5 10 10 10h3 M17 14l3 3-3 3 M4 17h3c1.5 0 2.5-1 3.5-2 M17 4l3 3-3 3 M13.5 9C14.5 8 15.5 7 17 7h3',
  trash: 'M5 7h14 M9 7V4h6v3 M7 7l1 13h8l1-13',
} as const;

export type IconName = keyof typeof PATHS;

export function Icon({ name, size = 14 }: { name: IconName; size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={2} strokeLinecap="round" strokeLinejoin="round" aria-hidden>
      <path d={PATHS[name]} fill={name === 'play' || name === 'stop' || name === 'record' ? 'currentColor' : 'none'} />
    </svg>
  );
}
