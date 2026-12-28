// The player's files, loaded when the first movie needs them and shared by every player on the page.
//
// js/player.js and assets/ (reflashed.wasm, gles2_sigs.json, gl_extra.json, fonts/ ...) are beside this script or under
// config.publicPath. On a page with the browser extension they come from it.

import type { GLSignatures } from '../gl/signatures';
import { config, extension, Reflashed } from './options/config';

/** This script's address. */
export const scriptUrl = findScriptUrl();

function findScriptUrl(): string {
  const current = document.currentScript as HTMLScriptElement | null;
  if (current?.src) {
    return current.src;
  }

  const ours = [...document.scripts].reverse().find((s) => /reflashed[^/]*\.js(\?|$)/.test(s.src));
  return ours ? ours.src : location.href;
}

function publicPath(): string {
  const path = config().publicPath;
  return path ? new URL(String(path).replace(/\/?$/, '/'), location.href).href : new URL('.', scriptUrl).href;
}

export const assetUrl = (name: string) => publicPath() + 'assets/' + name;

/** The extension's own pages make their helper threads from a file (player/host/engine/helper-thread.ts). */
export const helperScript = () =>
  /^[a-z-]*extension:$/.test(location.protocol) ? publicPath() + 'js/helper.js' : undefined;

/** Whether the player's own files are on disk, in an extension, so only the movie is downloaded. */
export const isPlayerLocal = () => (extension ? !extension.remote : /^[a-z-]*extension:/.test(assetUrl('')));

// each of these is loaded once; again after a failure
const pending = new Map<string, Promise<unknown>>();

function once<T>(key: string, load: () => Promise<T>): Promise<T> {
  let promise = pending.get(key) as Promise<T> | undefined;
  if (!promise) {
    promise = load().catch((e) => {
      pending.delete(key);
      throw e;
    });
    pending.set(key, promise);
  }

  return promise;
}

const addScript = (url: string) =>
  new Promise<void>((resolve, reject) => {
    const script = document.createElement('script');
    script.src = url;
    script.onload = () => resolve();
    script.onerror = () => reject(new Error('cannot load ' + url));
    document.head.append(script);
  });

/** window.ReflashedEngine and window.FlashSettings. */
export const loadPlayerScript = () =>
  once<void>('player', () => (extension ? extension.scripts() : addScript(publicPath() + 'js/player.js')));

// ---- which player the browser can run

const validates = (...body: number[]) => {
  try {
    return WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, ...body]));
  } catch {
    return false;
  }
};

// one function each, with the instruction in it
const hasTailCalls = () => validates(1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 6, 1, 4, 0, 18, 0, 11);
const hasExceptions = () => validates(1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 8, 1, 6, 0, 6, 64, 25, 11, 11);
const hasSimd = () =>
  validates(1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11);

const NEEDS = 'Reflashed needs a newer browser: Chrome or Edge 95, Firefox 100, Safari 16.4, or later.';

/**
 * reflashed.wasm uses wasm tail calls (Chrome 112, Firefox 121); reflashed_nt.wasm has none and is about 6 to 10 %
 * slower. Safari always gets the second one: its versions 18 to 26.0 crash now and then in tail calls, inside
 * JavaScriptCore. Some builds of the extension have only the second.
 *
 * reflashed_mt.wasm paints with several processors, where the page may share memory with its workers.
 */
function wasmName(): string {
  if (ONLY_NO_TAIL_CALLS || !hasTailCalls() || /^Apple/.test(navigator.vendor)) {
    return 'reflashed_nt.wasm';
  }

  return !extension && WASM_BYTES[WITH_THREADS] && canShareMemory() ? WITH_THREADS : 'reflashed.wasm';
}

const WITH_THREADS = 'reflashed_mt.wasm';

/**
 * Only for a page that its server isolates from other sites' (the headers Cross-Origin-Opener-Policy and
 * Cross-Origin-Embedder-Policy), and only worth it with a processor to spare.
 */
function canShareMemory(): boolean {
  if (!window.crossOriginIsolated || !(navigator.hardwareConcurrency > 1)) {
    return false;
  }

  try {
    return !!new WebAssembly.Memory({ initial: 1, maximum: 32768, shared: true });
  } catch {
    return false;
  }
}

// ---- its download, for the loading screens

/** How far a download is. */
export interface Download {
  loaded: number;
  /** 0: not known. */
  total: number;
  startedAt: number;
  done: boolean;
}

export const newDownload = (): Download => ({
  loaded: 0,
  total: 0,
  startedAt: performance.now(),
  done: false,
});

export const PROGRESS_INTERVAL_MS = 80;

export const wasmDownload: Download = { loaded: 0, total: 0, startedAt: 0, done: false };

const showProgress = () => Reflashed.players.forEach((player) => player._progress());

async function countBytes(response: Response): Promise<void> {
  const reader = response.body!.getReader();
  let shownAt = 0;

  for (;;) {
    const { done, value } = await reader.read();
    if (done) {
      break;
    }

    wasmDownload.loaded += value.length;
    if (performance.now() - shownAt > PROGRESS_INTERVAL_MS) {
      shownAt = performance.now();
      showProgress();
    }
  }

  wasmDownload.total ||= wasmDownload.loaded;
  showProgress();
}

async function compilePlayer(): Promise<WebAssembly.Module> {
  if (!hasExceptions() || !hasSimd()) {
    throw new Error(NEEDS);
  }

  const name = wasmName();
  if (extension) {
    return extension.module(name);
  }

  wasmDownload.loaded = 0;
  wasmDownload.startedAt = performance.now();
  const response = await fetch(assetUrl(name));
  if (!response.ok) {
    throw new Error(name + ': HTTP ' + response.status);
  }

  // a compressed answer does not say how long it gets: the build writes that into WASM_BYTES
  wasmDownload.total =
    WASM_BYTES[name] ||
    (!response.headers.get('content-encoding') && +(response.headers.get('content-length') ?? 0)) ||
    0;
  // counted on a copy: compiling the answer itself keeps the browser's cache of compiled code
  countBytes(response.clone()).catch(() => {});
  return WebAssembly.compileStreaming(response).catch(async () =>
    WebAssembly.compile(await (await fetch(assetUrl(name))).arrayBuffer()),
  );
}

/** The compiled player. */
export const loadWasm = () =>
  once('wasm', async () => {
    const module = await compilePlayer();
    wasmDownload.done = true;
    showProgress();
    return module;
  });

/** The parameter types of the OpenGL ES calls (src/gl). */
export const loadGlSignatures = () =>
  once('signatures', async () => {
    // the build's own files
    const load = async (name: string) =>
      (extension
        ? JSON.parse(new TextDecoder().decode(await extension.asset(name)))
        : await (await fetch(assetUrl(name))).json()) as GLSignatures;

    const [es2, extra] = await Promise.all([load('gles2_sigs.json'), load('gl_extra.json')]);
    return { ...es2, ...extra };
  });

// ---- players start one after another: each needs hundreds of MB while it does

let queue: Promise<unknown> = Promise.resolve();
let queued = 0;

/** Whether another player is starting. */
export const isStarting = () => queued > 0;

export function startInTurn<T>(start: () => Promise<T>): Promise<T> {
  queued++;
  const started = queue.then(start).finally(() => queued--);
  queue = started.catch(() => {});
  return started;
}
