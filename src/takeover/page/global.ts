// window.Reflashed, before the page's scripts: a page's own configuration joins ours instead of replacing it.

import type { ExtensionHost, ReflashedConfig, ReflashedGlobal } from '../../element/options/config';

const global = { config: { favorFlash: false } } as {
  config: Partial<ReflashedConfig>;
  host?: ExtensionHost;
};

/** The object; reflashed.js fills in what is missing. */
export const Reflashed = global as ReflashedGlobal;

/** Another copy of ours has the page: the extension beside the userscript, or a site's player that ran first. */
export function isTaken(): boolean {
  const there = Object.getOwnPropertyDescriptor(window, 'Reflashed');
  return !!there?.get || !!(there?.value as Partial<ReflashedGlobal> | undefined)?.__loaded;
}

export function defineReflashed(host: ExtensionHost): void {
  // where we start late, the page has its configuration there already
  const { Reflashed: before } = window as { Reflashed?: Partial<ReflashedGlobal> };
  const config = Object.assign(Reflashed.config, before?.config);
  // joined, never replaced: `Reflashed.config = {...}` would otherwise drop every default
  Object.defineProperty(Reflashed, 'config', {
    enumerable: true,
    get: () => config,
    set: (theirs: Partial<ReflashedConfig>) => void Object.assign(config, theirs),
  });
  Reflashed.host = host;
  Object.defineProperty(window, 'Reflashed', {
    configurable: false,
    enumerable: true,
    get: () => Reflashed,
    set: (value?: Partial<ReflashedGlobal>) => {
      if (value && value !== Reflashed && value.config) {
        Reflashed.config = value.config;
      }
    },
  });
}
