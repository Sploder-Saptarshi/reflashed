// reflashed.js: plays a page's Flash content on WebAssembly. One tag is all a page needs:
//
//   <script src="https://host/reflashed.js"></script>
//
// It puts a <reflashed-player> in the place of every Flash <object> and <embed>, also of those added later, and does
// nothing where the real Flash Player is installed, or Ruffle's extension. Its options go into window.Reflashed = { config: { ... } } before
// the tag, or belong to one player: docs/API.md.

import { version } from '../../package.json';
import { config, extension, initConfig, Reflashed, TAG } from './options/config';
import { watchFrames } from './page/frames';
import { patchCollections } from './page/lookups';
import { giveBack, scan, watchPage } from './page/page-content';
import { handPluginToRuffle, hasRealFlash, spoofPlugin } from './page/plugin';
import { hasRuffleExtension, onRuffleExtension } from './page/ruffle-extension';
import { definePlayer, type ReflashedPlayer } from './player-element';

const RUFFLE = "Ruffle's extension is installed";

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
    if (!extension) {
      watchFrames();
    }
  }

  onRuffleExtension(() => {
    Reflashed.deactivated = RUFFLE;
    handPluginToRuffle();
    giveBack();
  });
}

function whyDeactivated(): string | null {
  if (hasRuffleExtension()) {
    return RUFFLE;
  }

  if (config().favorFlash !== false && hasRealFlash()) {
    return 'Flash Player is installed';
  }

  return config().polyfills === false ? 'config.polyfills=false' : null;
}
