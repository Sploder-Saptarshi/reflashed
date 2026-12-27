// What the address says when a page's frame shows the extension's player page: takeover/page/wasm.ts writes it,
// extension/src/player.ts reads it.

import type { ReflashedConfig } from '../element/options/config';

export interface FrameRequest {
  url: string;
  /** The movie's HTML parameters. */
  params: Record<string, unknown>;
  /** Options of the page's player: of FRAME_OPTIONS. */
  set: Record<string, unknown>;
}

/** Options that the frame's player gets too. */
export const FRAME_OPTIONS = [
  'autoplay',
  'volume',
  'quality',
  'baseUrl',
  'storage',
  'socketProxy',
  'openUrl',
  'contextMenu',
  'forceScale',
  'forceAlign',
  'letterbox',
  'frameRate',
  'playerVersion',
  'scriptSeconds',
  'wheel',
  'gamepad',
  'windowColor',
  'showLoading',
] as const satisfies (keyof ReflashedConfig)[];

/**
 * The request after the player page's '#', or null for text that is not one. Any page can put the player page in a
 * frame, with any text there: of the options only those that a page's frame sends count. Others, like `camera`, would
 * let that page answer the player's questions in the visitor's place.
 */
export function readFrameRequest(hash: string): Partial<FrameRequest> | null {
  try {
    const request = JSON.parse(decodeURIComponent(hash)) as Partial<FrameRequest> | null;
    const set = Object.entries(request?.set ?? {}).filter(([name]) =>
      (FRAME_OPTIONS as readonly string[]).includes(name),
    );
    return { ...request, set: Object.fromEntries(set) };
  } catch {
    return null;
  }
}
