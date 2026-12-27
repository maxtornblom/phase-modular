import { describe, expect, it } from 'vitest';
import { DEFAULT_SETTINGS, normalizeSettings } from '../src/core/settings';

describe('normalizeSettings', () => {
  it('returns defaults for undefined/garbage', () => {
    for (const raw of [undefined, null, 5, 'x', [], () => 1, { outputLevel: 'loud' }]) {
      const s = normalizeSettings(raw);
      expect(s.outputLevel).toBe(DEFAULT_SETTINGS.outputLevel);
      expect(s).toEqual(DEFAULT_SETTINGS);
    }
  });
  it('clamps numbers', () => {
    expect(normalizeSettings({ outputLevel: 7, knobSensitivity: 0.01 })).toMatchObject({ outputLevel: 1, knobSensitivity: 0.25 });
    expect(normalizeSettings({ outputLevel: -1, knobSensitivity: 99 })).toMatchObject({ outputLevel: 0, knobSensitivity: 4 });
    expect(normalizeSettings({ outputLevel: NaN }).outputLevel).toBe(1);
  });
  it('snaps enums to defaults when invalid', () => {
    const s = normalizeSettings({ exportBars: 5, lookahead: 'x', partBars: 3, uiScale: 2, cableStyle: 'zigzag', startupGenre: 'nope' });
    expect(s).toEqual(DEFAULT_SETTINGS);
  });
  it('keeps valid values and fills partial objects', () => {
    const s = normalizeSettings({ exportBars: 'song', lookahead: 'stable', uiScale: 1.25, startupGenre: 'techno', showMeters: false });
    expect(s.exportBars).toBe('song');
    expect(s.lookahead).toBe('stable');
    expect(s.uiScale).toBe(1.25);
    expect(s.showMeters).toBe(false);
    expect(s.autosave).toBe(true);
    expect(s.checkUpdates).toBe(true);
    expect(normalizeSettings({ checkUpdates: false }).checkUpdates).toBe(false);
  });
  it('defaults are self-consistent', () => {
    expect(normalizeSettings(DEFAULT_SETTINGS)).toEqual(DEFAULT_SETTINGS);
  });
});
