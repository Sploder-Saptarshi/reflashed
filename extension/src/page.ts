// The page's own world, before any of its scripts: gives the player (reflashed.js, next in the manifest's order) its glue
// to the extension, and stands in for Ruffle.

import type { ExtensionHost } from '../../src/element/config';
import { ask, askNow } from './page/bridge-client';
import { isHooked, pageFetch } from './page/fetch';
import { defineReflashed, Reflashed } from './page/global';
import { applyPageConfig } from './page/ruffle/config';
import { replacementTag } from './page/ruffle/elements';
import { defineRufflePlayer } from './page/ruffle/global';
import { hearMadeKeys } from './page/ruffle/keys';
import { addRuffleMethods, followPage, type RufflePlayer } from './page/ruffle/player';
import { compile, compileAsset, playInFrame } from './page/wasm';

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
  frame: playInFrame,
  fetch: pageFetch,
  hooked: isHooked,
  settings: () => ask('options'),
  define: addRuffleMethods,
  tag: replacementTag,
});

const players = () => (Reflashed.players ?? []) as unknown as RufflePlayer[];
hearMadeKeys(players);
followPage(players);
defineRufflePlayer();
