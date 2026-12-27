// What a movie keeps between visits, as it goes to the page's store and comes back (src/player/host/files/storage.ts).

import { expect, test } from '@playwright/test';
import { HostContext } from '../../src/player/host/context';
import type { Files } from '../../src/player/host/files/app-bundle';
import { createStorage } from '../../src/player/host/files/storage';
import type { HostOptions } from '../../src/player/host/host-options';
import type { PlayerExports, StorageRequest } from '../../src/player/options';
import { MemoryStorage, storageOf } from './lib/page';

const HOME = '/var/mobile/Containers/Data/Application/AIR';
const SHARED = '/Documents/#SharedObjects/x1/localhost/save.sol';
const DOCUMENT = '/Documents/notes.txt';

/** A player's files: what the movie writes, and what the store puts there before it starts. */
function createMovie(
  store: MemoryStorage,
  storeKey = 'http://a.com/game.swf',
  options: Partial<HostOptions> = {},
) {
  const files = new Map<string, Uint8Array<ArrayBuffer>>();
  const logged: string[] = [];
  let changed: (path: string, isRemoved: boolean) => void = () => {};

  const context = new HostContext({
    store: storageOf(store),
    storeKey,
    log: (text) => logged.push(text),
    ...options,
  } as HostOptions);
  const storage = createStorage(context, {
    setOnChange: (listener) => (changed = listener),
    add: (path: string, bytes: Uint8Array<ArrayBuffer>) => {
      files.set(path, bytes);
      changed(path, false);
    },
    read: (path: string) => files.get(path) ?? null,
  } as Partial<Files> as Files);

  const writeAt = (path: string, ...bytes: number[]) => {
    files.set(path, Uint8Array.from(bytes));
    changed(path, false);
  };
  const write = (path: string, ...bytes: number[]) => writeAt(HOME + path, ...bytes);
  const remove = (path: string) => {
    files.delete(HOME + path);
    changed(HOME + path, true);
  };
  const restored = () => {
    storage.restore();
    return Object.fromEntries([...files].map(([path, bytes]) => [path.slice(HOME.length), [...bytes]]));
  };

  return { ...storage, context, logged, write, writeAt, remove, restored };
}

test('files come back as they were written', () => {
  const store = new MemoryStorage();
  const bytes = Array.from({ length: 256 }, (_, i) => i);
  const movie = createMovie(store);
  movie.write(SHARED, ...bytes);
  movie.write(DOCUMENT, 4, 5);
  movie.save();

  expect(createMovie(store).restored()).toEqual({ [SHARED]: bytes, [DOCUMENT]: [4, 5] });
});

test("a site's movies share its SharedObjects; other files are each movie's own", () => {
  const store = new MemoryStorage();
  const movie = createMovie(store, 'http://a.com/one.swf');
  movie.write(SHARED, 1);
  movie.write(DOCUMENT, 2);
  movie.save();

  expect(createMovie(store, 'http://a.com/two.swf').restored()).toEqual({ [SHARED]: [1] });
});

test("temporary files and caches are not kept, nor what is outside the app's home", () => {
  const store = new MemoryStorage();
  const movie = createMovie(store);
  movie.write('/tmp/a', 1);
  movie.write('/Library/Caches/b', 2);
  movie.writeAt('/app/c', 3);
  movie.writeAt(HOME + '2/Documents/d', 4);
  movie.save();
  expect(Object.keys(store)).toEqual([]);
});

test('a removed file leaves the store', () => {
  const store = new MemoryStorage();
  const movie = createMovie(store);
  movie.write(SHARED, 1);
  movie.write(DOCUMENT, 2);
  movie.save();

  movie.remove(SHARED);
  movie.save();
  expect(createMovie(store).restored()).toEqual({ [DOCUMENT]: [2] });
});

test('what the movie kept is not written back while it is restored', () => {
  const store = new MemoryStorage();
  store.setItem('reflashed:so:' + SHARED, 'AQ==');
  const movie = createMovie(store);
  movie.restored();

  // another tab's movie has saved meanwhile
  store.setItem('reflashed:so:' + SHARED, 'Ag==');
  movie.save();
  expect(store.getItem('reflashed:so:' + SHARED)).toBe('Ag==');
});

test('a full store loses only what does not fit', () => {
  class Small extends MemoryStorage {
    override setItem(key: string, value: string): void {
      if (value.length > 8) {
        throw new Error('QuotaExceededError');
      }

      super.setItem(key, value);
    }
  }
  const store = new Small();
  const movie = createMovie(store);
  movie.write(SHARED, ...Array<number>(100).fill(1));
  movie.write(DOCUMENT, 2);
  movie.save();

  expect(movie.logged).toEqual([expect.stringContaining('QuotaExceededError')]);
  expect(createMovie(store).restored()).toEqual({ [DOCUMENT]: [2] });
});

test('a damaged entry of the store loses only itself', () => {
  const store = new MemoryStorage();
  const folder = 'reflashed:so:/Documents/#SharedObjects/';
  store.setItem(folder + 'a.sol', 'YQ==');
  store.setItem(folder + 'bad.sol', 'not base64!');
  store.setItem(folder + 'b.sol', 'Yg==');

  const movie = createMovie(store);
  expect(Object.keys(movie.restored())).toEqual([
    '/Documents/#SharedObjects/a.sol',
    '/Documents/#SharedObjects/b.sol',
  ]);
  expect(movie.logged).toEqual([expect.stringContaining('bad.sol')]);
  expect(store.length).toBe(3);
});

// flashlegacy.com: the page has a Proxy in localStorage's place, through which `length` throws
test('a store whose length cannot be read is still restored', () => {
  const store = new MemoryStorage();
  store.setItem('reflashed:so:' + SHARED, 'AQ==');
  const proxy = new Proxy(store, {
    get: (target, name) => {
      if (name === 'length') {
        throw new Error('illegal invocation');
      }

      const value = Reflect.get(target, name) as unknown;
      return typeof value === 'function' ? value.bind(target) : value;
    },
  });
  expect(createMovie(proxy).restored()).toEqual({ [SHARED]: [1] });
});

test('without a store nothing is kept, and nothing fails', () => {
  const movie = createMovie(new MemoryStorage(), 'x', { store: null });
  movie.write(SHARED, 1);
  movie.save();
  expect(movie.restored()).toEqual({ [SHARED]: [1] });
});

// the other side is native/platform/system/shared_object_limits.c: bytes, or NO_LIMIT (-2), or -1 for none at all
test("the player is told the site's limit in its own words", () => {
  const limitFor = (limit: number) => {
    const movie = createMovie(new MemoryStorage(), 'x', { storageLimit: () => limit });
    movie.context.memory.exports = {
      memory: new WebAssembly.Memory({ initial: 1 }),
    } as unknown as PlayerExports;
    return (movie.imports.host_storage_limit as (at: number, length: number) => number)(0, 0);
  };

  expect(limitFor(102_400)).toBe(102_400);
  // any amount
  expect(limitFor(-1)).toBe(-2);
  // the visitor allows none
  expect(limitFor(0)).toBe(-1);
});

test('a question about more room is answered once, however often the page answers', async () => {
  const requests: StorageRequest[] = [];
  const answers: number[][] = [];
  const movie = createMovie(new MemoryStorage(), 'x', {
    storageRequest: (request) => requests.push(request),
  });
  const memory = new WebAssembly.Memory({ initial: 1 });
  new TextEncoder().encodeInto('http://a.com/', new Uint8Array(memory.buffer, 8));
  movie.context.memory.exports = {
    memory,
    reflashed_storage_answer: (id: number, allow: number) => answers.push([id, allow]),
  } as unknown as PlayerExports;

  (movie.imports.host_storage_request as (...args: number[]) => number)(7, 8, 13, 200_000, 500);
  expect(requests[0]).toMatchObject({ url: 'http://a.com/', need: 200_000, used: 500 });

  requests[0].answer(true);
  requests[0].answer(false);
  // not from inside the movie's own call
  expect(answers).toEqual([]);
  await new Promise((done) => setTimeout(done, 10));
  expect(answers).toEqual([[7, 1]]);
});
