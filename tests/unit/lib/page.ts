// The little of a browser that some of the player's sources ask for, in Node: an address and a localStorage, new for
// each test and gone after it.
//
// A source that looks at them when it is loaded has to be imported in a test, with `await import`, not at the top.

import { test } from '@playwright/test';

/** localStorage: as there, Object.keys() gives its keys. */
export class MemoryStorage {
  [key: string]: unknown;

  get length(): number {
    return Object.keys(this).length;
  }

  key(i: number): string | null {
    return Object.keys(this)[i] ?? null;
  }

  getItem(key: string): string | null {
    return Object.hasOwn(this, key) ? (this[key] as string) : null;
  }

  setItem(key: string, value: string): void {
    this[key] = String(value);
  }

  removeItem(key: string): void {
    delete this[key];
  }
}

export const storageOf = (storage: MemoryStorage) => storage as unknown as Storage;

/** Sets `location`, `localStorage`, `window` and a `document` without scripts for each test of the file. */
export function fakePage(address = 'https://www.site.com/page.html'): void {
  const before = new Map<string, PropertyDescriptor | undefined>();
  const set = (name: string, value: unknown) =>
    Object.defineProperty(globalThis, name, { value, configurable: true, writable: true });

  test.beforeEach(() => {
    for (const name of ['location', 'localStorage', 'window', 'document']) {
      before.set(name, Object.getOwnPropertyDescriptor(globalThis, name));
    }

    set('location', new URL(address));
    set('localStorage', new MemoryStorage());
    set('window', {});
    set('document', { currentScript: null, scripts: [] });
  });

  test.afterEach(() => {
    for (const [name, descriptor] of before) {
      if (descriptor) {
        Object.defineProperty(globalThis, name, descriptor);
      } else {
        delete (globalThis as Record<string, unknown>)[name];
      }
    }
  });
}
