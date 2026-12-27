// Ruffle's options, for pages written for Ruffle, as ours.

import type { ReflashedConfig, UrlRewrite } from '../../../element/options/config';
import type { SocketRoute } from '../../../player/options';
import { Reflashed } from '../global';

/** Options as Ruffle names them (https://ruffle.rs/js-docs): pages give anything. */
export type RuffleConfig = Record<string, unknown>;

/** What a movie gets that sets nothing: loadedConfig shows it. */
export const DEFAULTS: RuffleConfig = {
  allowScriptAccess: false,
  parameters: {},
  autoplay: 'auto',
  backgroundColor: null,
  letterbox: 'fullscreen',
  unmuteOverlay: 'visible',
  upgradeToHttps: true,
  compatibilityRules: true,
  favorFlash: true,
  warnOnUnsupportedContent: true,
  logLevel: 'error',
  showSwfDownload: false,
  contextMenu: 'on',
  preloader: true,
  splashScreen: true,
  maxExecutionDuration: 15,
  base: null,
  menu: true,
  allowFullscreen: false,
  salign: '',
  fullScreenAspectRatio: '',
  forceAlign: false,
  quality: null,
  scale: 'showAll',
  forceScale: false,
  frameRate: null,
  wmode: 'window',
  publicPath: null,
  polyfills: true,
  playerVersion: null,
  preferredRenderer: null,
  openUrlMode: 'allow',
  allowNetworking: 'all',
  openInNewTab: null,
  socketProxy: [],
  fontSources: [],
  defaultFonts: {},
  credentialAllowList: [],
  playerRuntime: 'flashPlayer',
  gamepadButtonMapping: {},
  urlRewriteRules: [],
  scrollingBehavior: 'smart',
  deviceFontRenderer: 'embedded',
  backgroundExecutionMode: 'mainThread',
};

/** Not options of ours: what to play, or how Ruffle itself works. */
const IGNORED = new Set([
  'url',
  'data',
  'swfFileName',
  'publicPath',
  'polyfills',
  'favorFlash',
  'jit',
  'fontSources',
  'defaultFonts',
]);

const OTHER_NAMES: Record<string, string> = {
  parameters: 'flashVars',
  backgroundColor: 'bgcolor',
  allowFullscreen: 'allowFullScreen',
  gamepadButtonMapping: 'gamepad',
};

export const lower = (value: unknown) => (typeof value === 'string' ? value.toLowerCase() : value);

/** A text is a whole address in Ruffle's rules, and "$" nothing special in what replaces it. */
const urlRewrites = (rules: Iterable<UrlRewrite>): UrlRewrite[] =>
  [...rules].map(([from, to]) =>
    typeof from === 'string'
      ? [
          new RegExp('^' + from.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '$'),
          String(to).replace(/\$/g, '$$$$'),
        ]
      : [from, to],
  );

/**
 * Ruffle never asks for a socket policy file, so a server behind such a page's WebSocket may not have one: Waddle
 * Forever's closes the connection. The page has named the server itself, and its scripts could talk to it anyway.
 */
const socketRoutes = (routes: unknown): unknown =>
  Array.isArray(routes)
    ? routes.map((route: SocketRoute | null): SocketRoute | null => route && { ...route, skipsPolicy: true })
    : routes;

export function toOurOptions(config: RuffleConfig | null | undefined): Partial<ReflashedConfig> {
  const ours: Partial<ReflashedConfig> = {};
  for (const [name, value] of Object.entries(config || {})) {
    if (value === undefined || value === null || IGNORED.has(name)) {
      continue;
    }

    switch (name) {
      case 'allowScriptAccess':
        ours[name] = typeof value === 'boolean' ? (value ? 'always' : 'never') : value;
        break;
      case 'contextMenu':
        ours.contextMenu = !(value === false || lower(value) === 'off');
        break;
      case 'splashScreen':
      case 'preloader':
        ours.showLoading = ours.showLoading !== false && value !== false;
        break;
      case 'openUrlMode':
        ours.openUrl = lower(value) as ReflashedConfig['openUrl'];
        break;
      case 'letterbox':
        ours.letterbox = lower(value) as string;
        break;
      case 'autoplay':
        ours.autoplay = lower(value) as ReflashedConfig['autoplay'];
        break;
      case 'urlRewriteRules':
        ours.urlRewrites = urlRewrites(value as Iterable<UrlRewrite>);
        ours.showRewrites = true;
        break;
      case 'maxExecutionDuration': {
        const seconds = Number(typeof value === 'object' ? (value as { secs: number }).secs : value);
        if (seconds > 0 && seconds !== DEFAULTS.maxExecutionDuration) {
          ours.scriptSeconds = seconds;
        }

        break;
      }

      case 'socketProxy':
        ours.socketProxy = socketRoutes(value);
        break;
      case 'scrollingBehavior':
        ours.wheel = lower(value) === 'always' ? 'page' : '';
        break;
      default:
        ours[OTHER_NAMES[name] || name] = value;
    }
  }

  return ours;
}

/** What the page has done with Ruffle so far. */
export const page = {
  /** It knows Ruffle: its movies get the names of Ruffle's elements. */
  usesRuffle: false,
  /** RufflePlayer.config. */
  config: {} as RuffleConfig,
};

export function applyPageConfig(): void {
  Object.assign(Reflashed.config, toOurOptions(page.config));
  if (page.config.polyfills === false) {
    Reflashed.config.polyfills = false;
  }
}

export function setPageConfig(config: RuffleConfig): void {
  page.config = config;
  applyPageConfig();
}
