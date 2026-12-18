import { beforeEach, describe, expect, it } from 'vitest';
import { randomizeAll, toggleTrackSolo } from '../src/state/actions';
import { store } from '../src/state/store';

const solo = () => store.get().patch.mixer?.solo ?? [];

describe('toggleTrackSolo', () => {
  beforeEach(() => randomizeAll('acid'));
  it('add (Ctrl/Cmd click) solos several, a plain click replaces, a second plain click clears', () => {
    toggleTrackSolo('a', true);
    toggleTrackSolo('b', true);
    expect(solo()).toEqual(['a', 'b']);
    toggleTrackSolo('b');
    expect(solo()).toEqual(['b']);
    toggleTrackSolo('b');
    expect(solo()).toEqual([]);
    toggleTrackSolo('a', true);
    toggleTrackSolo('a', true);
    expect(solo()).toEqual([]);
  });
});
