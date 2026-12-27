// navigator.plugins and navigator.mimeTypes: whether the real Flash Player is there, and a stand-in for it.

import { FLASH_MIME } from '../../common/flash-types';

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

/** A list of plug-ins or types with one more entry at its end. */
const withEntry = <T extends PluginArray | MimeTypeArray>(list: T, entry: object, name: string) =>
  new Proxy(list, {
    get(target, key): unknown {
      switch (key) {
        case name:
        case String(target.length):
          return entry;
        case 'length':
          return target.length + 1;
        case 'namedItem':
          return (n: string) => (n === name ? entry : target.namedItem(n));
        case 'item':
          return (i: number) => (i === target.length ? entry : target.item(i));
      }

      const value = Reflect.get(target, key, target);
      return typeof value === 'function' ? value.bind(target) : value;
    },
  });

/** Lets scripts that look for the plug-in (swfobject) find Flash 32, so that they embed the movie instead of a hint. */
export function spoofPlugin(): void {
  try {
    const type = {
      type: FLASH_MIME,
      suffixes: 'swf',
      description: NAME,
      enabledPlugin: null as object | null,
    };

    const plugin = {
      name: NAME,
      description: 'Shockwave Flash 32.0 r0',
      filename: 'reflashed.js',
      length: 1,
      0: type,
      __reflashed: true,
      item: (i: number) => (i === 0 ? type : null),
      namedItem: (n: string) => (n === FLASH_MIME ? type : null),
    };

    type.enabledPlugin = plugin;

    const add = (list: 'plugins' | 'mimeTypes', entry: object, name: string) => {
      const native = Object.getOwnPropertyDescriptor(Navigator.prototype, list)!.get as (
        this: Navigator,
      ) => PluginArray | MimeTypeArray;
      Object.defineProperty(navigator, list, {
        configurable: true,
        get: () => withEntry(native.call(navigator), entry, name),
      });
    };

    add('plugins', plugin, NAME);
    add('mimeTypes', type, FLASH_MIME);
  } catch {
    // a browser that does not let us: only the page's own test fails
  }
}
