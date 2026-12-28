// What ReflashedEngine.start() takes and gives.

import type { GLSignatures } from '../gl/signatures';
import type { FlashHost } from './host';
import type { CommandName, PageCall } from './host/page/commands';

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

/** Where connections to a server go. */
export interface SocketRoute {
  host?: string;
  port?: number | string;
  proxyUrl: string;
  /** The server is not asked for its policy file: every movie of the page may connect. */
  skipsPolicy?: boolean;
}

/** Which WebSocket stands for a TCP connection. */
export type SocketProxy =
  | string
  | SocketRoute[]
  | ((host: string, port: number, tls: boolean) => string | WebSocket | null | undefined);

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
  title?: string;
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
  /** A function is asked when the movie takes them, before its first frame. */
  flashVars?: string | (() => string);
  /** Asked before each turn until it says true: whether the movie is there. */
  onMovie?: () => boolean;
  quality?: string;
  /** What relative addresses in the movie are relative to (default: the movie's own). */
  baseUrl?: string;

  // ---- the player's files
  wasm: WebAssembly.Module | ArrayBuffer;
  /** gles2_sigs.json merged with gl_extra.json. */
  sigs: GLSignatures;
  /** The folder with fonts/ and settings.swf. */
  assets?: string;
  /** A helper thread's script, where the page's policy forbids making one from text: the extension's. */
  helperScript?: string;
  /** In place of `assets`: the browser extension's files. */
  asset?: (name: string) => Promise<ArrayBuffer>;
  assetSync?: (name: string) => Uint8Array | null;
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
  /** The glass of the About window and the player's other Windows 7 windows, as #rrggbb. */
  windowColor?: string;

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
  /** Whether to raise the browser's question for a camera (1) or microphone (2) now (default: always). */
  capturePrompt?: (kind: number) => boolean;
  openURL?: OpenUrl;
  /** Ask before a movie opens a link. */
  confirmURL?: boolean;
  onFSCommand?: (command: string, args: string) => void;
  /** Another address for a load or a link, which the movie sees. */
  replaceUrl?: (url: string) => string;
  /** Where a load really goes; the movie sees the address it asked for. */
  rewriteUrl?: (url: string) => string;
  fetch?: Fetch;
  fetchSync?: (relativeUrl: string) => Uint8Array | null;
  /**
   * Where TCP connections go, as WebSockets (scripts/socket-proxy.ts): an address with {host}, {port} and {tls}, a list
   * of { host, port, proxyUrl }, or a function that gives the address or null. Default: refused.
   */
  socketProxy?: SocketProxy;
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
  /** One of the plug-in's own methods (native/platform/page/page_methods.c). */
  call(op: number, args?: PageCall): unknown;
  /** The plug-in's CallFunction(): ExternalInterface's request, as XML. */
  callFunction(xml: string): string | undefined;
  /** A command of the context menu. */
  cmd(name: CommandName | number, argument?: string | number): number;
  /** A key that no keyboard sent, by its name (KeyboardEvent.key) or Flash's key code. */
  press(isDown: boolean, name: string, code?: number): void;
  /** The ids of the context menu's items when it was last up. */
  menu?: string[];
}

/** reflashed.wasm's exports: functions, but for its memory, table and globals. */
export type PlayerExports = {
  memory: WebAssembly.Memory;
  __indirect_function_table: WebAssembly.Table;
  __stack_pointer: WebAssembly.Global;
  __c_longjmp: WebAssembly.Tag;
  malloc: PlayerFunction;
  free: PlayerFunction;
  // switches, for looking for faults
  reflashed_jit_enabled: WebAssembly.Global<'i32'>;
  reflashed_jit_trace: WebAssembly.Global<'i32'>;
  objc_trace: WebAssembly.Global<'i32'>;
  fw_vfs_trace: WebAssembly.Global<'i32'>;
  reflashed_astrace: WebAssembly.Global<'i32'>;
} & Record<string, PlayerFunction>;

export type PlayerFunction = (...args: (number | bigint)[]) => number;
