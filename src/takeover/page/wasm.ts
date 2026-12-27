// WebAssembly on pages whose Content-Security-Policy forbids it: Chrome lets the bridge compile for them. Firefox keeps
// the bridge's modules from the page, so there the movie plays in a frame of the extension's own page
// (extension/src/player.ts), without ExternalInterface.

import type { ReflashedConfig } from '../../element/options/config';
import type { ReflashedPlayer } from '../../element/player-element';
import { ask, askNow, connected } from './bridge-client';

/** What the address says when a page's frame shows the extension's player page. */
export interface FrameRequest {
  url: string;
  /** The movie's HTML parameters. */
  params: Record<string, unknown>;
  /** Options of the page's player. */
  set: Record<string, unknown>;
}

const NativeModule = WebAssembly.Module;

/** The smallest module there is, to try with. */
const EMPTY = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0]);

/** Whether the page forbids it; null until something was compiled. */
let forbidden: boolean | null = null;

const isPolicyError = (e: unknown) =>
  /unsafe-eval|Content.Security|CSP|by embedder/i.test((e as Error).message);

/** Runs `compile`, unless the page forbids it: then undefined. */
function tryHere<T>(compile: () => T): T | undefined {
  if (forbidden) {
    return undefined;
  }

  try {
    return compile();
  } catch (e) {
    if (!isPolicyError(e)) {
      throw e;
    }

    forbidden = true;
    return undefined;
  }
}

export async function compileAsset(name: string): Promise<WebAssembly.Module> {
  if (!forbidden) {
    try {
      return await WebAssembly.compile(await ask('asset', { name }));
    } catch (e) {
      if (!isPolicyError(e)) {
        throw e;
      }

      forbidden = true;
    }
  }

  return ask('module', { name });
}

export const compile = (bytes: BufferSource): WebAssembly.Module =>
  tryHere(() => new NativeModule(bytes)) ?? askNow('compile', { bytes });

/** Options that the frame's player gets too. */
const FRAME_OPTIONS = [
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

async function needsFrame(): Promise<boolean> {
  if (forbidden === null && tryHere(() => new NativeModule(EMPTY))) {
    forbidden = false;
  }

  if (!forbidden) {
    return false;
  }

  await connected;
  try {
    new WebAssembly.Instance(askNow('compile', { bytes: EMPTY }));
    return false;
  } catch {
    return true;
  }
}

/**
 * A frame to play the movie in, where nothing else works, for the player to put in itself; null: something else works.
 */
export async function makeFrame(player: ReflashedPlayer, url: string): Promise<HTMLIFrameElement | null> {
  if (!(await needsFrame())) {
    return null;
  }

  const set: Record<string, unknown> = { baseUrl: document.baseURI };
  for (const name of FRAME_OPTIONS) {
    const value: unknown = player.option(name);
    if (value !== undefined && value !== null && typeof value !== 'function') {
      set[name] = value;
    }
  }

  const request: FrameRequest = { url, params: { ...player.params }, set };
  const frame = document.createElement('iframe');
  frame.allow = 'autoplay; fullscreen; camera; microphone';
  frame.style.cssText = 'position:absolute;inset:0;width:100%;height:100%;border:0';
  frame.src = await ask('page', { hash: JSON.stringify(request) });
  return frame;
}
