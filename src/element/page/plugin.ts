// navigator.plugins and navigator.mimeTypes: whether the real Flash Player is there, and a stand-in for it.

import { FLASH_MIME, FLASH_TYPES } from '../../common/flash-types';

const NAME = 'Shockwave Flash';

type Marked = { __reflashed?: boolean; filename?: string };

/** The real plug-in: not our own stand-in, nor Ruffle's. */
export function hasRealFlash(): boolean {
  const real = (plugin: Marked | null | undefined) =>
    !!plugin && !plugin.__reflashed && plugin.filename !== 'ruffle.js';

  try {
    return (
      real((navigator.plugins as unknown as Record<string, Marked>)?.[NAME]) ||
      real(
        (navigator.mimeTypes as unknown as Record<string, { enabledPlugin?: Marked }>)?.[FLASH_MIME]
          ?.enabledPlugin,
      )
    );
  } catch {
    return false;
  }
}

/**
 * An object of one of the browser's own classes, so that `instanceof` says so. Its members have to be on itself (those
 * of the prototype work on the browser's objects only) and hidden, as the browser's are from JSON.stringify().
 */
function make(prototype: object, members: Record<string, unknown>): object {
  const made = Object.create(prototype) as object;
  for (const name of Object.keys(members)) {
    Object.defineProperty(made, name, { value: members[name], configurable: true });
  }

  return made;
}

/** The entries by number, by name, and by item() and namedItem(). */
function fill<T extends object>(list: object, entries: T[], nameOf: (entry: T) => string): void {
  entries.forEach((entry, i) => {
    Object.defineProperty(list, nameOf(entry), { value: entry, configurable: true });
    Object.defineProperty(list, i, { value: entry, configurable: true, enumerable: true });
  });

  Object.defineProperties(list, {
    length: { value: entries.length },
    item: { value: (i: number) => entries[i >>> 0] ?? null },
    namedItem: { value: (name: string) => entries.find((entry) => nameOf(entry) === String(name)) ?? null },
  });
}

/**
 * Our stand-in says that it is Ruffle's from here on. Ruffle takes any other plug-in for the real one and leaves the
 * page alone, and its own goes in only where there is none, so pages keep this one.
 */
export function handPluginToRuffle(): void {
  const plugin = navigator.plugins.namedItem(NAME) as Marked | null;
  if (plugin?.__reflashed) {
    Object.defineProperty(plugin, 'filename', { value: 'ruffle.js' });
  }
}

/** Lets scripts that look for the plug-in (swfobject) find Flash 32, so that they embed the movie instead of a hint. */
export function spoofPlugin(): void {
  try {
    const { plugins, mimeTypes } = navigator;
    if (plugins.namedItem(NAME)) {
      return;
    }

    const plugin = make(Plugin.prototype, {
      name: NAME,
      description: 'Shockwave Flash 32.0 r0',
      filename: 'reflashed.js',
      __reflashed: true,
    }) as Plugin;

    const types = FLASH_TYPES.map(
      (type) =>
        make(MimeType.prototype, {
          type,
          suffixes: type === 'application/futuresplash' ? 'spl' : 'swf',
          description: NAME,
          enabledPlugin: plugin,
        }) as MimeType,
    );
    fill(plugin, types, ({ type }) => type);

    const allPlugins = make(PluginArray.prototype, { refresh: () => {} });
    fill(allPlugins, [...plugins, plugin], ({ name }) => name);
    const allTypes = make(MimeTypeArray.prototype, {});
    fill(allTypes, [...mimeTypes, ...types], ({ type }) => type);

    for (const [list, value] of [
      ['plugins', allPlugins],
      ['mimeTypes', allTypes],
    ] as const) {
      Object.defineProperty(navigator, list, { configurable: true, get: () => value });
    }
  } catch {
    // a browser that does not let us: only the page's own test fails
  }
}
