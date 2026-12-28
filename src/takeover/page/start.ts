// The page's own world, before any of its scripts: gives the player (reflashed.js, which runs next) its glue to the
// extension or the userscript, and stands in for Ruffle.

import type { ExtensionHost } from '../../element/options/config';
import { ask, askNow } from './bridge-client';
import { pageFetch } from './fetch';
import { defineReflashed, isTaken, Reflashed } from './global';
import { applyPageConfig } from './ruffle/config';
import { replacementTag } from './ruffle/elements';
import { defineRufflePlayer } from './ruffle/global';
import { hearMadeKeys } from './ruffle/keys';
import { addRuffleMethods, followPage, type RufflePlayer } from './ruffle/player';
import { compile, compileAsset, makeFrame } from './wasm';

/** `more`: what only one of the two has. */
export function startPage(more: Partial<ExtensionHost> = {}): void {
  if (isTaken()) {
    return;
  }

  const user: ExtensionHost['user'] = {};

  defineReflashed({
    user,
    ready: ask('settings').then((options) => {
      Object.assign(user, options);
      applyPageConfig();
    }),
    scripts: () => ask('player'),
    asset: (name) => ask('asset', { name }),
    assetSync: (name) => askNow('asset', { name }),
    module: compileAsset,
    compile,
    frame: makeFrame,
    fetch: pageFetch,
    define: addRuffleMethods,
    tag: replacementTag,
    ...more,
  });

  const players = () => (Reflashed.players ?? []) as unknown as RufflePlayer[];
  hearMadeKeys(players);
  followPage(players);
  defineRufflePlayer();
}
