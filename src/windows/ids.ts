// The ids by which the rest of the page's side finds the player's window or Settings panel.

export const WINDOW_ID = 'flash-settings';

/** The id of the element in the page whose shadow root holds the one with `id` (layer.ts). */
export const hostId = (id: string) => id + '-host';

export const WINDOW_HOST_ID = hostId(WINDOW_ID);
