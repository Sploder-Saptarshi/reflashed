// What a movie keeps between visits: SharedObjects, and the files it writes under Documents and Library.
//
// Both live in the app's home folder. The page's store (localStorage) has each file as base64:
//   reflashed:so:<path>                  SharedObjects, by site and path as in Flash Player: a site's movies share them
//   reflashed:<movie's address>:<path>   the movie's other files
// Files that changed are written once a frame. The site's storage limit is checked by the player (platform/system/shared_object_limits.c).

import { fromBase64, toBase64 } from '../../../common/base64';
import { listOf } from '../../../common/list-of';
import { errorMessage, type HostContext, type HostImports } from '../context';
import type { Files } from './app-bundle';

const HOME = '/var/mobile/Containers/Data/Application/AIR';
const SHARED_OBJECTS = '/Documents/#SharedObjects/';
const SHARED_OBJECT_PREFIX = 'reflashed:so:';

// what host_storage_limit says in place of a number of bytes
const NO_LIMIT = -2;
const NO_STORAGE = -1;

function keysOf(store: Pick<Storage, 'length' | 'key'>): string[] {
  try {
    return listOf(store.length, (i) => store.key(i) ?? '');
  } catch {
    // the page has a Proxy in localStorage's place, through which `length` throws (flashlegacy.com)
    return Object.keys(store);
  }
}

export function createStorage(context: HostContext, files: Files) {
  const { memory, options, log, logVerbose } = context;
  const { store } = options;
  const moviePrefix = `reflashed:${options.storeKey}:`;
  /** Files that changed since the last save, by their path in HOME: whether they were removed. */
  const changed = new Map<string, boolean>();
  let isRestoring = false;

  const keyOf = (path: string) =>
    (path.startsWith(SHARED_OBJECTS) ? SHARED_OBJECT_PREFIX : moviePrefix) + path;

  files.setOnChange((path, isRemoved) => {
    if (isRestoring || !store || !path.startsWith(HOME + '/')) {
      return;
    }

    const inHome = path.slice(HOME.length);
    if (!/^\/(tmp|Library\/Caches)\//.test(inHome)) {
      changed.set(inHome, isRemoved);
    }
  });

  const saveFile = (path: string, isRemoved: boolean) => {
    const key = keyOf(path);
    const bytes = isRemoved ? null : files.read(HOME + path);
    if (!bytes) {
      store!.removeItem(key);
      return;
    }

    const value = toBase64(bytes);
    if (store!.getItem(key) !== value) {
      store!.setItem(key, value);
    }
  };

  const save = () => {
    for (const [path, isRemoved] of changed) {
      try {
        saveFile(path, isRemoved);
      } catch (e) {
        log('[store] ' + errorMessage(e));
      }
    }

    changed.clear();
  };

  const restore = () => {
    if (!store) {
      return;
    }

    isRestoring = true;
    try {
      for (const key of keysOf(store)) {
        const prefix = [SHARED_OBJECT_PREFIX, moviePrefix].find((start) => key.startsWith(start));
        const path = prefix && key.slice(prefix.length);

        if (path && keyOf(path) === key) {
          try {
            files.add(HOME + path, fromBase64(store.getItem(key)!));
          } catch (e) {
            log(`[store] ${key}: ${errorMessage(e)}`); // the movie runs without this one, which stays in the store
          }
        }
      }
    } catch (e) {
      log('[store] ' + errorMessage(e)); // the movie runs without what it kept
    } finally {
      isRestoring = false;
    }
  };

  const imports: HostImports = {
    // the bytes a movie's site may keep
    host_storage_limit: (urlAt: number, length: number) => {
      const limit = options.storageLimit(memory.text(urlAt, length));
      return limit < 0 ? NO_LIMIT : limit || NO_STORAGE;
    },

    // a flush() over the limit asks the visitor
    host_storage_request: (id: number, urlAt: number, length: number, need: number, used: number) => {
      const url = memory.text(urlAt, length);
      let isAnswered = false;

      const answer = (allow: boolean) => {
        if (isAnswered) {
          return;
        }

        isAnswered = true;
        setTimeout(() => {
          try {
            memory.exports.reflashed_storage_answer(id, Number(allow));
          } catch (e) {
            log('[store] ' + errorMessage(e));
          }
        }, 0);
      };

      logVerbose(`[store] ${url} asks for ${need} bytes (${used} used)`);
      options.storageRequest({ url, need, used, answer });
      return 0;
    },
  };

  return { imports, save, restore };
}
