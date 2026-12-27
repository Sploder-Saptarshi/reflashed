// The options (docs/API.md), as a page, one player or the Global Settings window gives them.

import type { Fetch, OpenUrl, StorageRequest } from '../player/options';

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
  /**
   * A site's SharedObjects: 'ask' (as Flash Player, over 100 KB), 'allow', 'deny', bytes, or a function that answers.
   */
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
  /** As with Ruffle's rules: the movie sees the new addresses, and links get them too. */
  showRewrites: boolean;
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
