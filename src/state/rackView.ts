// Which rack the rack panel shows: 'main' (the first rack), 'master' (the master chain) or an extra rack's id.
// UI state only, never saved in the patch.
export type RackView = string;
let view: RackView = 'main';

export const getRackView = (): RackView => view;

export function setRackView(v: RackView) {
  view = v;
}

/** The rack a module lives in, as a view id. */
export const rackOf = (m: { rack?: string }): RackView => m.rack ?? 'main';
