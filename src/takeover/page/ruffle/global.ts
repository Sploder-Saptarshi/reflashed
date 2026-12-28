// window.RufflePlayer: stands in for Ruffle, whether the site brings its own copy or the visitor also has Ruffle's
// extension.

import { page, type RuffleConfig, setPageConfig } from './config';
import { createRufflePlayer } from './elements';

/**
 * The version's date is today's: sites that prefer a new enough extension to their own copy then do not load that at
 * all.
 */
const source = {
  version: '1.0.0+' + new Date().toISOString().slice(0, 10),
  polyfill() {},
  pluginPolyfill() {},
  createPlayer: createRufflePlayer,
  options: {},
};

/** The page asks for Ruffle. */
const pickSource = () => {
  page.usesRuffle = true;
  return source;
};

const sources = {};
// Ruffle's extension registers under the same name: ours stays
Object.defineProperty(sources, 'extension', { get: () => source, set() {}, enumerable: true });
Object.defineProperty(sources, 'local', { get: pickSource, set() {}, enumerable: false });

/**
 * The visitor's Ruffle extension is at work, as it takes its turn: what it reads and sets then says nothing of the
 * page, and its configuration is not for our player.
 */
function isExtensions(): boolean {
  // the one way to know whose call this is, deprecated or not
  const data = (window.event as Partial<MessageEvent> | undefined)?.data as { to?: unknown } | undefined;
  return data?.to === 'ruffle_page';
}

/**
 * What the page sees. A copy of Ruffle that loads now takes "invoked" and "polyfills" over and leaves the page's movies
 * alone.
 */
const standIn = {
  version: '0.1.0',
  invoked: true,
  newestName: 'extension',
  sources,
  newest: pickSource,
  satisfying: pickSource,
  localCompatible: pickSource,
  local: pickSource,
  newestSourceName: () => 'extension',
  init() {},
  superseded() {},
  get config() {
    page.usesRuffle ||= !isExtensions();
    return page.config;
  },
  set config(config: RuffleConfig) {
    if (!isExtensions()) {
      page.usesRuffle = true;
      setPageConfig(config || {});
    }
  },
};

/** Changes what may be frozen. */
function tryTo(change: () => void): void {
  try {
    change();
  } catch {
    // then not
  }
}

/** The page sets RufflePlayer, or a copy of Ruffle has: its configuration joins ours, and it is told to stay quiet. */
function takeOver(theirs?: { config?: RuffleConfig; invoked?: boolean } | null): void {
  if (isExtensions()) {
    // it starts nothing where Ruffle has started already
    tryTo(() => theirs && (theirs.invoked = true));
    return;
  }

  page.usesRuffle = true;
  if (!theirs || theirs === standIn) {
    return;
  }

  const { config } = theirs;
  if (config && config !== page.config) {
    setPageConfig({ ...config, ...page.config });
    tryTo(() => (theirs.config = { ...config, polyfills: false }));
  }

  tryTo(() => (theirs.invoked = true));
}

export function defineRufflePlayer(): void {
  const { RufflePlayer } = window as { RufflePlayer?: object };
  if (RufflePlayer) {
    takeOver(RufflePlayer);
  }

  // fails where Ruffle's extension got here first; it is quiet now
  tryTo(() =>
    Object.defineProperty(window, 'RufflePlayer', {
      configurable: false,
      enumerable: true,
      get: () => standIn,
      set: takeOver,
    }),
  );
}
