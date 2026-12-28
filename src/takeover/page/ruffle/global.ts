// window.RufflePlayer: stands in for Ruffle where the site brings its own copy. The visitor's Ruffle extension gets
// it back.

import { hasRuffleExtension, onRuffleExtension } from '../../../element/page/ruffle-extension';
import { page, type RuffleConfig, setPageConfig } from './config';
import { createRufflePlayer } from './elements';

/**
 * The version's date is today's: sites that prefer a new enough extension to their own copy then do not load that at
 * all.
 */
const source = {
  __reflashed: true,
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

const sources = { extension: source };
Object.defineProperty(sources, 'local', { get: pickSource, set() {}, enumerable: false });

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
    page.usesRuffle = true;
    return page.config;
  },
  set config(config: RuffleConfig) {
    page.usesRuffle = true;
    setPageConfig(config || {});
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

/** What Ruffle and pages put into RufflePlayer. */
type Theirs = { config?: RuffleConfig; invoked?: boolean; sources?: { extension?: unknown } };

/** Ruffle's extension, registered with the stand-in before we heard of it, and what takeOver() has changed of it. */
let extensionApi: { api: Theirs; config?: RuffleConfig } | undefined;

/** The page sets RufflePlayer, or a copy of Ruffle has: its configuration joins ours, and it is told to stay quiet. */
function takeOver(theirs?: Theirs | null): void {
  page.usesRuffle = true;
  if (!theirs || theirs === standIn) {
    return;
  }

  const { config } = theirs;
  // the stand-in's sources, which Ruffle's public API takes over
  if (theirs.sources === sources) {
    extensionApi = { api: theirs, config };
  }

  if (config && config !== page.config) {
    setPageConfig({ ...config, ...page.config });
    tryTo(() => (theirs.config = { ...config, polyfills: false }));
  }

  tryTo(() => (theirs.invoked = true));
}

export function defineRufflePlayer(): void {
  if (hasRuffleExtension()) {
    return;
  }

  // once Ruffle's extension is there, this is as a plain property, holding what the page had set
  let isTheirs = false;
  let theirs: unknown;
  onRuffleExtension(() => {
    isTheirs = true;
    theirs = Object.keys(page.config).length ? { config: page.config } : undefined;
    // it was there first: it starts after all, with the configuration that it came with
    if (extensionApi && extensionApi.api.sources?.extension !== source) {
      const { api, config } = extensionApi;
      tryTo(() => Object.assign(api, { config, invoked: false }));
      theirs = api;
    }
  });

  const { RufflePlayer } = window as { RufflePlayer?: Theirs };
  if (RufflePlayer) {
    takeOver(RufflePlayer);
  }

  // fails where Ruffle's extension got here first
  tryTo(() =>
    Object.defineProperty(window, 'RufflePlayer', {
      configurable: false,
      enumerable: true,
      get: () => (isTheirs ? theirs : standIn),
      set: (value: Parameters<typeof takeOver>[0]) => (isTheirs ? (theirs = value) : takeOver(value)),
    }),
  );
}
