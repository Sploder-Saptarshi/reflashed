// window.Reflashed, the object the page and the scripts share, with its options (settings/config.ts).

import type { Fetch } from '../../player/options';
import type { ReflashedConfig } from '../../settings/config';
import type { ReflashedPlayer } from '../player-element';

export type { ReflashedConfig, UrlRewrite } from '../../settings/config';

/**
 * What the page script of the browser extension or the userscript gives (takeover/page/start.ts): the files,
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
  /** A frame of the extension's to play the movie in where the page forbids WebAssembly; null: not needed. */
  frame(player: ReflashedPlayer, url: string): Promise<HTMLIFrameElement | null>;
  fetch: Fetch;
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
