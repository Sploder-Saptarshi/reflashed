// The options (docs/API.md) and window.Reflashed, the object the page and the scripts share.

import type { Fetch, OpenUrl, StorageRequest } from '../../player/options';
import type { ReflashedPlayer } from '../player-element';

/** The page's or one player's options. The HTML parameters of an <embed> (flashVars, scale, wmode ...) go here too. */
export interface ReflashedConfig {
  /** Replace the page's <object> and <embed> movies. */
  polyfills: boolean;
  /** Leave everything alone where the real Flash Player is installed. */
  favorFlash: boolean;
  /** 'on', 'off' (a click starts the movie) or 'auto': at once if the browser would play its sound. */
  autoplay: 'auto' | 'on' | 'off' | boolean;
  /** Where js/ and assets/ are, if not beside reflashed.js. */
  publicPath: string | null;
  /** Show a Flash plug-in in navigator.plugins, for scripts that look for one. */
  spoofPlugin: boolean;
  /** false: ActionScript 3 in the interpreter only. */
  jit: boolean | null;
  hwVideo: boolean | string;
  /** The player's log in the browser's console. */
  verbose: boolean;
  /** trace() output as reflashed-trace events. */
  trace: boolean;
  /** A site's SharedObjects: 'ask' (as Flash Player, over 100 KB), 'allow', 'deny', bytes, or a function that answers. */
  storage: 'ask' | 'allow' | 'deny' | number | ((request: StorageRequest) => unknown);
  /** Where they are kept. */
  store: 'local' | 'session' | 'none' | Storage;
  camera: 'ask' | 'allow' | 'deny' | ((request: { url: string | null }) => unknown);
  /** Links and forms the movie opens. */
  openUrl: 'allow' | 'confirm' | 'deny' | OpenUrl;
  /** A WebSocket proxy for TCP and RTMP (scripts/socket-proxy.ts). */
  socketProxy: unknown;
  /** ActionScript Workers. */
  workers: boolean;
  urlRewrites: UrlRewrite[] | ((url: string) => string | null | undefined) | null;
  /** http: addresses over https: on an https: page, whose browser refuses them otherwise. */
  upgradeToHttps: boolean;
  /** Device fonts: { 'Font name': 'address of a TrueType file' }. */
  fonts: Record<string, string> | null;
  contextMenu: boolean;
  /** Opens the page's own settings instead of the player's Global Settings window. */
  globalSettings: (() => void) | null;
  /** 0 to 1. */
  volume: number;
  forceScale: boolean;
  forceAlign: boolean;
  /** 'on': black over what lies outside the stage. */
  letterbox: string;
  frameRate: number | null;
  playerVersion: number | null;
  scriptSeconds: number | null;
  /** 'page': the wheel scrolls the page too. */
  wheel: string | null;
  /** A pad's buttons as keys: { south: 32, 'dpad-left': 37 ... }. */
  gamepad: Record<string, number> | null;
  /** The glass of the About window and the player's other Windows 7 windows, as #rrggbb. */
  windowColor: string | null;
  /** The visitor's setting only: a site that has a windowColor keeps it. */
  siteWindowColor: boolean;
  /** The loading screen. The play button and errors show either way. */
  showLoading: boolean;
  /** The base of the movie's relative addresses (default: the page's). */
  baseUrl: string | null;
  /** What to do with a script that runs over 15 seconds: 'ask', 'stop', 'continue' or a function that says. */
  scriptStuck: 'ask' | 'stop' | 'continue' | ((movie: { url: string | null }) => boolean);
  /** Instead of the browser's fetch. */
  fetch?: Fetch;
  /** The page's address, for the security rules (default: this one). */
  pageUrl?: string;
  [htmlParameter: string]: unknown;
}

export type UrlRewrite = [from: string | RegExp, to: string];

/**
 * What the page script of the browser extension or the userscript gives (extension/src/page/start.ts): the files,
 * and help on pages with a CSP.
 */
export interface ExtensionHost {
  /** The player comes over the network (a userscript): an extension has it on disk. */
  remote?: boolean;
  /** The visitor's own settings, filled in once `ready`. */
  user: Partial<ReflashedConfig>;
  ready: Promise<void>;
  /** Loads the player's scripts into the page. */
  scripts(): Promise<void>;
  asset(name: string): Promise<ArrayBuffer>;
  assetSync(name: string): Uint8Array | null;
  module(name: string): Promise<WebAssembly.Module>;
  compile(bytes: BufferSource): WebAssembly.Module;
  /** Plays the movie in a frame of the extension's where the page forbids WebAssembly; false: not needed. */
  frame(player: ReflashedPlayer, url: string): Promise<boolean>;
  fetch: Fetch;
  /** Whether the page has put its own fetch in the browser's place. */
  hooked(): boolean;
  /** Opens the extension's options. A userscript has none: the player's Global Settings window opens. */
  settings?(): unknown;
  /** Adds Ruffle's methods to the element. */
  define(player: typeof ReflashedPlayer): void;
  /** The element's tag for a page's 'object' or 'embed'. */
  tag(localName: string): string;
}

export interface ReflashedGlobal {
  config: ReflashedConfig;
  version: string;
  players: ReflashedPlayer[];
  /** The element's tag name. */
  TAG: string;
  /** Why the page's movies are left alone, or null. */
  deactivated: string | null;
  createPlayer(config?: Partial<ReflashedConfig>): ReflashedPlayer;
  /** Replaces the Flash content in `root` (default: the page) now. */
  scan(root?: ParentNode): void;
  newest(): ReflashedPlayer | null;
  /** Takes over after all where `deactivated`. */
  polyfill(): void;
  host?: ExtensionHost;
  __loaded?: boolean;
}

export const TAG = 'reflashed-player';
export const FLASH_MIME = 'application/x-shockwave-flash';

const DEFAULTS: ReflashedConfig = {
  polyfills: true,
  favorFlash: true,
  autoplay: 'auto',
  publicPath: null,
  spoofPlugin: true,
  jit: null,
  hwVideo: true,
  verbose: false,
  trace: false,
  storage: 'ask',
  store: 'local',
  camera: 'ask',
  openUrl: 'allow',
  socketProxy: null,
  workers: true,
  urlRewrites: null,
  upgradeToHttps: true,
  fonts: null,
  contextMenu: true,
  globalSettings: null,
  volume: 1,
  forceScale: false,
  forceAlign: false,
  letterbox: 'off',
  frameRate: null,
  playerVersion: null,
  scriptSeconds: null,
  wheel: null,
  gamepad: null,
  windowColor: null,
  siteWindowColor: true,
  showLoading: true,
  baseUrl: null,
  scriptStuck: 'ask',
};

/** window.Reflashed; the page may have made it, with its config, before this script ran. */
export const Reflashed = (window.Reflashed ??= {} as ReflashedGlobal);

/** The browser extension's or the userscript's glue, or null on a site that has the player itself. */
export const extension = Reflashed.host ?? null;

export const config = () => Reflashed.config;

export const logError = (e: unknown) => {
  if (config().verbose) {
    console.error('[reflashed]', e);
  }
};

let ownSettings: Partial<ReflashedConfig> = {};

/** Fills window.Reflashed in: called once, unless another copy of this script did. */
export function initConfig(version: string): void {
  delete Reflashed.host;
  Reflashed.config = Object.assign({}, DEFAULTS, Reflashed.config);
  Reflashed.__loaded = true;
  Reflashed.version = version;
  Reflashed.players = [];
  Reflashed.TAG = TAG;
  if (!extension?.settings) {
    // the player's Global Settings window (player/settings) keeps them for this site
    try {
      ownSettings =
        JSON.parse(localStorage.getItem('reflashed.settings:' + location.origin) || '{}').opts || {};
    } catch {
      // no storage
    }
  }
}

/** What the visitor chose, in the extension's options or in the Global Settings window: it wins over the page's. */
export const visitorOptions = (): Partial<ReflashedConfig> =>
  extension?.settings ? extension.user : ownSettings;

/** An option's name as an attribute of <reflashed-player>: socketProxy is socket-proxy. */
export const attributeName = (option: string) => option.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase());

/** Attributes already warned about: option() is asked again and again. */
const malformed = new Set<string>();

/**
 * An attribute's value as an option: true (also by itself), false, a number, JSON or the text. undefined for JSON that
 * does not parse, so that a typo leaves the page's option in force instead of stopping the player.
 */
export function attributeValue(name: string, text: string): unknown {
  if (text === '' || text === 'true') {
    return true;
  }

  if (text === 'false') {
    return false;
  }

  if (/^\d+(\.\d+)?$/.test(text)) {
    return +text;
  }

  if (!/^\s*[[{]/.test(text)) {
    return text;
  }

  try {
    return JSON.parse(text);
  } catch (e) {
    if (!malformed.has(name + '=' + text)) {
      malformed.add(name + '=' + text);
      console.warn(`[reflashed] ignoring the attribute ${name}: ${(e as Error).message}`);
    }

    return undefined;
  }
}
