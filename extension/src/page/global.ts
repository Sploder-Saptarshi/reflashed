// window.Reflashed, before the page's scripts: a page's own configuration joins ours instead of replacing it.

import type { ExtensionHost, ReflashedConfig, ReflashedGlobal } from '../../../src/element/options/config';

const global = { config: { favorFlash: false } } as {
  config: Partial<ReflashedConfig>;
  host?: ExtensionHost;
};

/** The object; reflashed.js fills in what is missing. */
export const Reflashed = global as ReflashedGlobal;

export function defineReflashed(host: ExtensionHost): void {
  Reflashed.host = host;
  Object.defineProperty(window, 'Reflashed', {
    configurable: false,
    enumerable: true,
    get: () => Reflashed,
    set: (value?: Partial<ReflashedGlobal>) => {
      if (value && value !== Reflashed && value.config) {
        Object.assign(Reflashed.config, value.config);
      }
    },
  });
}
