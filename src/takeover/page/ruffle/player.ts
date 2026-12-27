// The methods and properties of Ruffle's player on ours: element.ruffle(), and its older form, the same on the element.

import type { ReflashedPlayer } from '../../../element/player-element';
import { pageFetch } from '../fetch';
import { DEFAULTS, lower, page, type RuffleConfig, toOurOptions } from './config';
import { loadFonts } from './fonts';

/** What ruffle(1) gives. */
export type RuffleApi = Record<string, unknown>;

/** What load() takes: an address, or options with `url` or `data`. */
type Source = string | (RuffleConfig & { url?: string; data?: ArrayBuffer | ArrayLike<number> });

/** Our player with Ruffle's names on it. */
export interface RufflePlayer extends Omit<ReflashedPlayer, 'load'> {
  ruffle(version?: number): RuffleApi;
  _api?: RuffleApi;
  /** What the last load() got, and all options with it. */
  _last?: Source;
  _loaded?: RuffleConfig;
  /** It ran when the page was hidden. */
  _stoppedByHiding?: boolean;
  enterFullscreen(): void;
  exitFullscreen(): void;
  webkitRequestFullscreen?(): void;
}

/** The members of Ruffle's player are looked up by name. */
const membersOf = (player: RufflePlayer) => player as unknown as Record<string, unknown>;

export const fullscreenElement = () => document.fullscreenElement || document.webkitFullscreenElement;

/** Resolves when the player's state fits. */
function untilState(player: RufflePlayer, fits: (state: ReflashedPlayer['state']) => boolean): Promise<void> {
  return new Promise((resolve) => {
    const check = () => {
      if (fits(player.state)) {
        player.removeEventListener('reflashed-state', check);
        resolve();
      }
    };

    player.addEventListener('reflashed-state', check);
  });
}

/** Done once the movie is on its way, not when it plays: that may take a click. */
export async function load(player: RufflePlayer, source: Source): Promise<void> {
  const own: Exclude<Source, string> = typeof source === 'string' ? { url: source } : source || {};
  if (!('url' in own) && !('data' in own)) {
    throw new Error('Argument 0 must contain a `url` or `data` key');
  }

  const playerConfig = (player.config || {}) as RuffleConfig;
  const all: RuffleConfig = { ...DEFAULTS, ...page.config, ...playerConfig, ...own };
  const config = { ...toOurOptions(page.config), ...toOurOptions(playerConfig), ...toOurOptions(own) };

  player._loaded = all;
  player._last = own;
  delete player._given;
  page.usesRuffle = true;

  const fonts = await loadFonts(all);
  if (fonts) {
    config.fonts = { ...fonts, ...config.fonts };
  }

  const { data, url } = own;
  const movie = data
    ? {
        bytes: data instanceof Uint8Array ? data : new Uint8Array(data),
        name: (own.swfFileName as string) || 'movie.swf',
      }
    : url!;

  const loading = player._reload(movie, { config });
  if (typeof all.openInNewTab === 'function' && url) {
    void offerNewTab(player, url, all);
  }

  await Promise.race([untilState(player, (state) => state !== 'idle'), loading.catch(() => {})]);
}

/** Where the page can show a movie elsewhere, one that fails here says so. */
async function offerNewTab(player: RufflePlayer, movie: string, config: RuffleConfig): Promise<void> {
  await untilState(player, (state) => state !== 'idle' && state !== 'loading');
  if (player.state !== 'error') {
    return;
  }

  showMessage(player, "This movie can't play here.", 'Open in a new tab', () => {
    const url = new URL(movie, document.baseURI);
    for (const [name, value] of new URLSearchParams((config.parameters as string) || '')) {
      url.searchParams.set(name, value);
    }

    (config.openInNewTab as (url: URL) => void)(url);
  });
}

const MESSAGE_STYLE = `
  position: absolute; inset: 0; z-index: 5; box-sizing: border-box; padding: 8px; overflow: auto;
  display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 8px;
  background: #0b1f14; color: #fff; font: 14px sans-serif; text-align: center; white-space: pre-wrap`;

/** A text over the movie, with a button that closes it or does `action`. */
function showMessage(player: RufflePlayer, text: string, buttonText = 'Continue', action?: () => void): void {
  const box = document.createElement('div');
  const paragraph = document.createElement('p');
  const button = document.createElement('button');

  paragraph.textContent = text;
  button.textContent = buttonText;
  button.onclick = action ?? (() => box.remove());
  box.style.cssText = MESSAGE_STYLE;
  box.append(paragraph, button);
  player.shadowRoot!.append(box);
}

async function saveMovie(player: RufflePlayer): Promise<void> {
  const bytes = player._file?.bytes || (await (await pageFetch(player.swfUrl!)).arrayBuffer());
  const link = document.createElement('a');
  link.href = URL.createObjectURL(new Blob([bytes as BlobPart], { type: 'application/x-shockwave-flash' }));
  link.download = player._file?.name || 'movie.swf';
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 10_000);
}

type Methods = Record<string, (this: RufflePlayer, ...args: never[]) => unknown>;

const makeMethods = (ownPlay: () => Promise<ReflashedPlayer>) =>
  ({
    setFullscreen(on: boolean) {
      if (on) {
        this.enterFullscreen();
      } else {
        this.exitFullscreen();
      }
    },

    enterFullscreen() {
      void (this.requestFullscreen || this.webkitRequestFullscreen!).call(this);
    },

    exitFullscreen() {
      if (fullscreenElement() === (this as unknown as Element)) {
        void (document.exitFullscreen || document.webkitExitFullscreen!).call(document);
      }
    },

    displayMessage(text: string) {
      showMessage(this, text);
    },

    downloadSwf() {
      return saveMovie(this);
    },

    addFSCommandHandler(handler: (command: string, args: string) => void) {
      (this._fs ??= []).push(handler);
    },

    play() {
      if (this.state === 'running') {
        this.resume();
        return Promise.resolve(this);
      }

      return ownPlay.call(this);
    },

    callExternalInterface(name: string, ...args: unknown[]) {
      try {
        return this.callExternal(name, ...args);
      } catch (e) {
        // only what the movie's own function throws
        if (this.instance && typeof membersOf(this)[name] === 'function') {
          throw e;
        }
      }
    },

    reload() {
      const movie = this._last || this.swfUrl;
      return movie
        ? load(this, movie)
        : Promise.reject(new Error("Cannot reload if load wasn't first called"));
    },
  }) satisfies Methods & ThisType<RufflePlayer>;

/** As Ruffle reads a yes or no: any other word is no answer. */
const YES_NO: Record<string, boolean> = { true: true, false: false };
const yesNo = (text = '') => YES_NO[text.toLowerCase()];

/** The configuration of a movie that is in the page's markup: Ruffle has it from the parameters. */
function markupConfig({ swfUrl, original, params, _given }: RufflePlayer): RuffleConfig | null {
  if (!swfUrl || !original) {
    return null;
  }

  const config: RuffleConfig = { ...DEFAULTS, ...page.config, url: swfUrl };
  const { allowscriptaccess, menu, allowfullscreen, flashvars, bgcolor, ...others } = _given ?? params;
  const { allownetworking, base, quality, salign, scale, wmode } = others;
  const given: RuffleConfig = {
    allowNetworking: allownetworking,
    allowScriptAccess:
      allowscriptaccess &&
      (lower(allowscriptaccess) === 'always' ||
        (lower(allowscriptaccess) !== 'never' && new URL(swfUrl).origin === location.origin)),
    backgroundColor: bgcolor,
    base,
    menu: yesNo(menu),
    allowFullscreen: yesNo(allowfullscreen),
    parameters: flashvars,
    quality,
    salign,
    scale,
    wmode,
  };
  for (const [name, value] of Object.entries(given)) {
    if (value !== undefined) {
      config[name] = value;
    }
  }

  return config;
}

/** The header's fields that Ruffle has. */
const METADATA = [
  'width',
  'height',
  'frameRate',
  'numFrames',
  'swfVersion',
  'backgroundColor',
  'isActionScript3',
  'uncompressedLength',
] as const;

const READ_ONLY: Record<string, (player: RufflePlayer) => unknown> = {
  fullscreenEnabled: () => !!(document.fullscreenEnabled || document.webkitFullscreenEnabled),
  isFullscreen: (player) => fullscreenElement() === (player as unknown as Element),
  loadedConfig: (player) => player._loaded || markupConfig(player),
  suspended: (player) => !player.isPlaying,
};

const traceObserver: PropertyDescriptor & ThisType<RufflePlayer> = {
  configurable: true,
  get() {
    return this._tracer;
  },
  set(observer: RufflePlayer['_tracer']) {
    if (!this._tracer) {
      this.addEventListener('reflashed-trace', (e) => {
        if (typeof this._tracer === 'function') {
          this._tracer((e as CustomEvent<string>).detail);
        }
      });
    }

    this._tracer = observer;
  },
};

/**
 * A member that Flash's <object> or <embed> does not have. A page that knows nothing of Ruffle does not see it on the
 * player in their place: many wait for a function of the movie to be there.
 */
const onlyWithRuffle = (
  name: string,
  read: (player: RufflePlayer) => unknown,
): PropertyDescriptor & ThisType<RufflePlayer> => ({
  configurable: true,
  get() {
    return page.usesRuffle || !this.original ? read(this) : undefined;
  },
  set(value: unknown) {
    Object.defineProperty(this, name, { value, configurable: true, enumerable: true, writable: true });
  },
});

/** Puts them on our element; reflashed.js calls this before it defines it. */
export function addRuffleMethods(Player: typeof ReflashedPlayer): void {
  const members: PropertyDescriptorMap & ThisType<RufflePlayer> = {
    traceObserver,
    ruffle: {
      configurable: true,
      writable: true,
      value(this: RufflePlayer, version = 1) {
        page.usesRuffle = true;
        if (version !== 1) {
          throw new Error(`Version ${version} not supported.`);
        }

        return (this._api ??= makeApi(this));
      },
    },
  };

  const { play, ...methods } = makeMethods(Player.prototype.play);
  members.play = { value: play, configurable: true, writable: true };

  for (const [name, method] of Object.entries(methods)) {
    members[name] = onlyWithRuffle(name, () => method);
  }

  for (const [name, read] of Object.entries(READ_ONLY)) {
    members[name] = onlyWithRuffle(name, read);
  }

  Object.defineProperties(Player.prototype, members);
}

const API_METHODS = [
  'reload',
  'setFullscreen',
  'exitFullscreen',
  'downloadSwf',
  'displayMessage',
  'addFSCommandHandler',
  'callExternalInterface',
];

const API_PROPERTIES = ['volume', 'config', 'isPlaying', 'traceObserver', ...Object.keys(READ_ONLY)];

function makeApi(player: RufflePlayer): RuffleApi {
  const members = membersOf(player);
  const api: RuffleApi = {
    load: (source: Source) => load(player, source),
    resume() {
      if (player.state === 'ready') {
        player.play().catch(() => {});
      } else {
        player.resume();
      }
    },
    suspend: () => player.pause(),
    requestFullscreen: () => player.enterFullscreen(),
  };

  for (const name of API_METHODS) {
    api[name] = (...args: unknown[]) => (members[name] as (...args: unknown[]) => unknown)(...args);
  }

  for (const name of API_PROPERTIES) {
    Object.defineProperty(api, name, {
      enumerable: true,
      get: () => members[name],
      set: (value) => {
        members[name] = value;
      },
    });
  }

  Object.defineProperty(api, 'metadata', {
    enumerable: true,
    get() {
      const { metadata } = player;
      return metadata && Object.fromEntries(METADATA.map((name) => [name, metadata[name]]));
    },
  });

  // Ruffle knows 0 (nothing), 1 (loading) and 2 (loaded)
  Object.defineProperty(api, 'readyState', {
    enumerable: true,
    get: () => Math.max(0, Math.min(2, player.readyState)),
  });
  return api;
}

/** A hidden page's movies stop where the page asks for it; full screen turns a phone as the page says. */
export function followPage(players: () => RufflePlayer[]): void {
  document.addEventListener('visibilitychange', () => {
    for (const player of players()) {
      if (player._loaded?.backgroundExecutionMode !== 'none') {
        continue;
      }

      if (document.hidden) {
        player._stoppedByHiding = player.isPlaying;
        if (player._stoppedByHiding) {
          player.pause();
        }
      } else if (player._stoppedByHiding) {
        player._stoppedByHiding = false;
        player.resume();
      }
    }
  });

  const turnScreen = () => {
    const player = fullscreenElement() as unknown as RufflePlayer | null;
    const wanted = lower(player?._loaded?.fullScreenAspectRatio);
    // the DOM library does not know lock()
    const orientation = screen.orientation as
      (ScreenOrientation & { lock(o: string): Promise<void> }) | undefined;
    try {
      if (typeof wanted === 'string' && ['portrait', 'landscape', 'any'].includes(wanted)) {
        orientation?.lock(wanted).catch(() => {});
      } else if (!player && page.usesRuffle) {
        orientation?.unlock?.();
      }
    } catch {
      // no such thing here
    }
  };

  document.addEventListener('fullscreenchange', turnScreen);
  document.addEventListener('webkitfullscreenchange', turnScreen);
}
