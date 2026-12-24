// How the settings page on the site (site/settings.ts) and the userscript on it talk: DOM events with JSON in them.

import type { Settings } from '../extension/src/settings';

export const ASK = 'reflashed-settings';
export const TELL = 'reflashed-settings-are';

export interface Ask {
  id: number;
  changes?: Partial<Settings>;
}

export interface Tell {
  id: number;
  settings: Settings;
  /** Whether the manager lets the script read them before the page runs: the switches need that. */
  switches: boolean;
}
