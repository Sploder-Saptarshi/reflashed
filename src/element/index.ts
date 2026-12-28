// reflashed.js: plays a page's Flash content on WebAssembly. One tag is all a page needs:
//
//   <script src="https://host/reflashed.js"></script>
//
// It puts a <reflashed-player> in the place of every Flash <object> and <embed>, also of those added later, and does
// nothing where the real Flash Player is installed. Its options go into window.Reflashed = { config: { ... } } before
// the tag, or belong to one player: docs/API.md.

import { version } from '../../package.json';
import { config, extension, initConfig, Reflashed, TAG } from './options/config';
import { watchFrames } from './page/frames';
import { patchCollections } from './page/lookups';
import { scan, watchPage } from './page/page-content';
import { hasRealFlash, spoofPlugin } from './page/plugin';
import { holdOffRuffle } from './page/ruffle';
import { definePlayer, type ReflashedPlayer } from './player-element';

// a page may hold the script twice
if (!Reflashed.__loaded) {
  initConfig(version);
  Reflashed.deactivated = whyDeactivated();

  Reflashed.scan = (root) => scan(root);
  Reflashed.newest = () => Reflashed.players.at(-1) ?? null;
  Reflashed.polyfill = () => {
    Reflashed.deactivated = null;
    scan();
  };
  Reflashed.createPlayer = (playerConfig) => {
    definePlayer();
    const player = document.createElement(TAG) as ReflashedPlayer;
    if (playerConfig) {
      player.config = playerConfig;
    }

    return player;
  };

  definePlayer();
  if (!Reflashed.deactivated) {
    if (config().spoofPlugin !== false) {
      spoofPlugin();
    }

    patchCollections();
    watchPage();
    // the extension and the userscript stand in for Ruffle altogether
    if (!extension) {
      holdOffRuffle();
      watchFrames();
    }
  }
}

function whyDeactivated(): string | null {
  if (config().favorFlash !== false && hasRealFlash()) {
    return 'Flash Player is installed';
  }

  return config().polyfills === false ? 'config.polyfills=false' : null;
}
