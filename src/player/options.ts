// What AIRPlayer.start() takes and gives.

import type { FlashHost } from './host';

/** The HTML parameters of an <object> or <embed>, as the page has them. */
export interface MovieParams {
  scale?: string;
  salign?: string;
  bgcolor?: string;
  menu?: string;
  wmode?: string;
  base?: string;
  play?: string;
  loop?: string;
  /** The movie cannot change its scale mode or alignment. */
  forceScale?: boolean;
  forceAlign?: boolean;
}

/** Another way for the player's requests: the browser extension's, or the page's own `fetch` option. */
export type Fetch = (url: string, init?: RequestInit) => Promise<Response>;

/** Where getURL and navigateToURL go. */
export type OpenUrl = (url: string, target: string, post?: Uint8Array | null, headers?: string) => void;

/** A SharedObject's flush() needs more room than the movie's site has. */
export interface StorageRequest {
  url: string;
  /** Bytes. */
  need: number;
  used: number;
  answer(allow: boolean): void;
}

export type PrivacyAnswer = 'allow' | 'deny' | 'ask';

/** A FileReference dialog the movie opened. */
export interface FileQuery {
  kind: 'save' | 'open' | 'multiple';
  name?: string;
  filters: { description?: string; extensions: string[] }[];
}

export interface PlayerOptions {
  // ---- the movie
  swf: Uint8Array | ArrayBuffer | null;
  /** Its absolute address: relative loads, the security sandbox and storage go by it. */
  swfUrl?: string;
  /** An address of the same bytes: a big movie is then dropped once the player has read it. */
  swfAgain?: string | null;
  /** The file's name (default: from swfUrl). */
  name?: string;
  params?: MovieParams;
  flashVars?: string;
  quality?: string;
  /** What relative addresses in the movie are relative to (default: the movie's own). */
  baseUrl?: string;

  // ---- the player's files
  wasm: WebAssembly.Module | ArrayBuffer;
  /** gles2_sigs.json merged with gl_extra.json. */
  sigs: Record<string, unknown>;
  /** The folder with fonts/ and settings.swf. */
  assets?: string;
  /** In place of `assets`: the browser extension's files. */
  asset?: (name: string) => Promise<ArrayBuffer>;
  assetSync?: (name: string) => Uint8Array;
  /** Compiles the JIT's modules where the page's policy forbids it. */
  compile?: (bytes: BufferSource) => WebAssembly.Module;
  /** Device fonts, before the built-in ones: { 'Font name': 'address of a TrueType file' }. */
  fonts?: Record<string, string>;

  // ---- its place on the page
  /** The stage's CSS size now. */
  size(): [width: number, height: number];
  dpr?: number;
  /** The element that goes full screen and then gives the size (default: the canvas). */
  fullscreenElement?: HTMLElement;
  /** Whose key events go to the movie (default: the window). */
  keys?: EventTarget;
  /** The object ExternalInterface callbacks are added to (default: the player). */
  eiTarget?: object;
  /** Its id. */
  objectId?: string;
  eiWindow?: object;
  /** false: no context menu. */
  menu?: boolean;
  /** In place of the Global Settings window. */
  globalSettings?: () => unknown;
  volume?: number;
  /** Frames a second, whatever the movie says. */
  frameRate?: number;
  /** The version number the movie sees. */
  playerVersion?: number;
  /** 'page': the wheel scrolls the page too. */
  wheel?: string;
  /** A pad's buttons as keys: { south: 32, 'dpad-left': 37 } (Ruffle's names, Flash's key codes). */
  gamepad?: Record<string, number>;

  // ---- what the movie may do
  allowScriptAccess?: string;
  allowNetworking?: string;
  allowFullScreen?: string;
  allowFullScreenInteractive?: string;
  /** The page those are checked against (default: this one). */
  pageUrl?: string;
  /** Bytes a movie's site may keep in SharedObjects; -1: any (default: the Settings panel's). */
  storageLimit?: (url: string) => number;
  /** Default: the Settings panel asks. */
  storageRequest?: (request: StorageRequest) => void;
  /** Where SharedObjects are kept; null: nowhere. */
  store?: Pick<Storage, 'getItem' | 'setItem' | 'removeItem' | 'key' | 'length'> | null;
  /** Camera and microphone (default: the Settings panel's answer). */
  privacy?: () => PrivacyAnswer;
  /** Asks the visitor for them (default: the Settings panel). */
  privacyRequest?: (answer: (allow: boolean) => void) => void;
  capturePrompt?: unknown;
  openURL?: OpenUrl;
  /** Ask before a movie opens a link. */
  confirmURL?: boolean;
  onFSCommand?: (command: string, args: string) => void;
  /** Where a load really goes; the movie sees the address it asked for. */
  rewriteUrl?: (url: string) => string;
  fetch?: Fetch;
  fetchSync?: (relativeUrl: string) => Uint8Array | null;
  /**
   * Where TCP connections go, as WebSockets (tools/socketproxy.ts): an address with {host}, {port} and {tls}, a list of
   * { host, port, proxyUrl }, or a function that gives the address or null. Default: refused.
   */
  socketProxy?: unknown;
  /** false: no ActionScript Workers. */
  workers?: boolean;
  fileDialog?: (query: FileQuery) => Promise<unknown>;
  /** Seconds a script may run. */
  scriptSeconds?: number;
  /** Asked after 15 seconds of an ActionScript 1 or 2 script; true ends it (default: Flash's question). */
  scriptStuck?: () => boolean;

  // ---- how it runs
  /** false: ActionScript 3 in the interpreter only. */
  jit?: boolean;
  /** The browser's video decoder: false, or 'prefer-hardware' and the like. */
  hwVideo?: boolean | string;

  // ---- events and logs
  onFrame?: () => void;
  onError?: (error: Error) => void;
  log?: (text: string) => void;
  verbose?: boolean;
  /** trace() output in the log. */
  asTrace?: boolean;

  // ---- for the player's own movies and the tests
  /** Keeps AIR's app:/ address: the Settings movie. */
  appSandbox?: boolean;
  /** Behaves as the stand-alone player: fscommand("quit"), full screen without a click. */
  projector?: boolean;
  /** Keeps the drawing buffer, to read pixels from. */
  test?: boolean;
  /** An object to become the player, for tests that watch it before start() returns. */
  player?: object;
  /** Lines of the stack in the log of a crash. */
  stack?: number;
  audio?: boolean;
  glLog?: boolean;
  fontLog?: boolean;
  lcTrace?: boolean;
  vfsTrace?: boolean;
  jitTrace?: number;
  trace?: unknown;
  traceN?: number;
}

/** A running movie. */
export interface FlashPlayer {
  canvas: HTMLCanvasElement;
  gl: WebGL2RenderingContext;
  host: FlashHost;
  exports: PlayerExports;
  startOpts: PlayerOptions;
  dpr: number;
  /** Frames shown so far. */
  frames: number;
  /** Milliseconds spent in the player. */
  busyMs: number;
  ready: boolean;
  running: boolean;
  stopped?: boolean;
  /** The movie asked to end (projector). */
  quit?: boolean;
  error: string | null;
  resize(): void;
  pause(): void;
  resume(): void;
  stop(): void;
  setVolume(volume: number): void;
  /** One of the plug-in's own methods (reflashed/plat/pageapi.c). */
  call(op: number, args?: PageCall): unknown;
  /** A command of the context menu. */
  cmd(name: string, arg?: number): void;
  menuAt(x: number, y: number): unknown;
  press(...args: unknown[]): void;
  /** What stop() undoes. */
  _off: (() => void)[];
  [more: string]: unknown;
}

/** The arguments of a page call: a number, two texts, numbers; `text`: the answer is a text. */
export interface PageCall {
  n?: number;
  a?: string;
  b?: string;
  v?: number[];
  text?: boolean;
}

/** air_player.wasm's exports: functions, but for its memory, table and globals. */
export type PlayerExports = {
  memory: WebAssembly.Memory;
  __indirect_function_table: WebAssembly.Table;
  __stack_pointer: WebAssembly.Global;
  __c_longjmp: WebAssembly.Tag;
} & Record<string, (...args: (number | bigint)[]) => number>;
