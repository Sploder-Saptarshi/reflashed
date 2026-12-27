// From the page's configuration (config.ts) to the player's options (player/options.ts).

import { pageFsCommand } from '../../common/fs-command';
import type { PlayerOptions, PrivacyAnswer } from '../../player/options';
import { rewriteAddress, shownAddress } from '../movie/request';
import type { ReflashedPlayer } from '../player-element';
import { config, extension, type ReflashedConfig } from './config';

/** Options that go to the player as they are. */
const PASSED_ON = [
  'socketProxy',
  'fonts',
  'pageUrl',
  'frameRate',
  'playerVersion',
  'scriptSeconds',
  'wheel',
  'gamepad',
  'windowColor',
] as const;

export function playerOptions(player: ReflashedPlayer): Partial<PlayerOptions> {
  const options: Partial<PlayerOptions> = {
    ...htmlOptions(player),
    ...engineOptions(player),
    ...storageOptions(player),
    ...cameraOptions(player),
    ...linkOptions(player),
    baseUrl: player.option('baseUrl') || document.baseURI,
    volume: player.volume,
    onFSCommand: (command, args) => fsCommand(player, command, args),
    replaceUrl: (url) => shownAddress(player, url),
    rewriteUrl: (url) => rewriteAddress(player, url),
  };

  for (const name of PASSED_ON) {
    const value = player.option(name);
    if (value) {
      Object.assign(options, { [name]: value });
    }
  }

  const scriptStuck = scriptLimit(player, options.scriptSeconds);
  if (scriptStuck) {
    options.scriptStuck = scriptStuck;
  }

  const globalSettings = extension ? extension.settings : player.option('globalSettings');
  if (typeof globalSettings === 'function') {
    options.globalSettings = globalSettings;
  }

  if (player.option('letterbox') === 'on') {
    options.onFrame = () => player._letterbox();
  }

  if (player.option('workers') === false) {
    options.workers = false;
  }

  if (player.option('contextMenu') === false) {
    options.menu = false;
  }

  if (extension) {
    const { fetch, compile, asset, assetSync } = extension;
    Object.assign(options, { fetch, compile, asset, assetSync });
  }

  const fetch = player.option('fetch');
  if (typeof fetch === 'function') {
    options.fetch = fetch;
  }

  return options;
}

/** What the parameters of the <object> or <embed> say. */
function htmlOptions(player: ReflashedPlayer): Partial<PlayerOptions> {
  const { params } = player;
  return {
    flashVars: () => [params.flashvars, player._earlyVariables()].filter(Boolean).join('&'),
    allowScriptAccess: params.allowscriptaccess,
    allowNetworking: params.allownetworking,
    allowFullScreen: params.allowfullscreen,
    allowFullScreenInteractive: params.allowfullscreeninteractive,
    quality: params.quality ? String(params.quality).toLowerCase() : undefined,
    params: {
      scale: params.scale?.trim().toLowerCase() || undefined,
      salign: params.salign,
      bgcolor: params.bgcolor,
      menu: params.menu,
      wmode: params.wmode,
      base: params.base,
      play: params.play,
      loop: params.loop,
      forceScale: player.option('forceScale') === true,
      forceAlign: player.option('forceAlign') === true,
    },
  };
}

/** How the player works, which the page's address can change too, for tests. */
function engineOptions(player: ReflashedPlayer): Partial<PlayerOptions> {
  const query = new URLSearchParams(location.search);
  return {
    jit: player.option('jit') !== false && query.get('jit') !== '0',
    hwVideo: query.get('hwvideo') === '0' ? false : query.get('hwvideo') || player.option('hwVideo'),
    test: query.has('test'),
    asTrace: !!player.option('trace') || !!player._tracer || query.has('astrace'),
    verbose: config().verbose,
  };
}

function storageOptions(player: ReflashedPlayer): Partial<PlayerOptions> {
  const options: Partial<PlayerOptions> = {};
  const storage = player.option('storage');

  if (storage === 'allow' || typeof storage === 'number') {
    options.storageLimit = (url) => {
      // the visitor's own "None" in the Settings panel stays
      const visitors = window.FlashSettings?.limitBytes(url) ?? 0;
      if (visitors === 0) {
        return 0;
      }

      return storage === 'allow' || visitors < 0 ? -1 : Math.max(storage, visitors);
    };
  } else if (storage === 'deny') {
    options.storageLimit = () => 0;
  } else if (typeof storage === 'function') {
    options.storageRequest = (request) =>
      Promise.resolve(storage(request)).then(
        (allow) => request.answer(!!allow),
        () => request.answer(false),
      );
  }

  const store = player.option('store');
  if (store && typeof store === 'object') {
    options.store = store;
  } else if (store === 'none') {
    options.store = null;
  } else if (store === 'session') {
    try {
      options.store = window.sessionStorage;
    } catch {
      options.store = null;
    }
  }

  return options;
}

function cameraOptions(player: ReflashedPlayer): Partial<PlayerOptions> {
  const camera = player.option('camera');
  // the visitor's own "Deny" in the Settings panel stays
  const denied = () => window.FlashSettings?.privacy(player.swfUrl ?? undefined) === 'deny';

  if (camera === 'allow' || camera === 'deny') {
    return { privacy: () => (denied() ? 'deny' : camera) };
  }

  if (typeof camera !== 'function') {
    return {};
  }

  let given: PrivacyAnswer = 'ask';
  return {
    privacy: () => (denied() ? 'deny' : given),
    privacyRequest: async (answer) => {
      let allow = false;
      try {
        allow = !!(await camera({ url: player.swfUrl }));
      } catch {
        // no answer is a no
      }

      given = allow ? 'allow' : 'deny';
      answer(allow);
    },
  };
}

function linkOptions(player: ReflashedPlayer): Partial<PlayerOptions> {
  const openUrl = player.option('openUrl');
  if (typeof openUrl === 'function') {
    return { openURL: openUrl };
  }

  switch (openUrl) {
    case 'deny':
      return { openURL: () => {} };
    case 'confirm':
      return { confirmURL: true };
  }

  return {};
}

/** The player asks about a running script this often (CorePlayer::CheckScriptStuck). */
const ASKS_EVERY_SECONDS = 15;
/** A question that follows the last one within this is about the same script: the 15 seconds, and some slack. */
const SAME_SCRIPT_MS = 17_000;

/** What ends an ActionScript 1 or 2 script that runs for long. */
function scriptLimit(player: ReflashedPlayer, seconds?: number): (() => boolean) | null {
  const stuck: ReflashedConfig['scriptStuck'] = player.option('scriptStuck');
  if (typeof stuck === 'function') {
    return () => stuck({ url: player.swfUrl });
  }

  if (stuck === 'stop' || stuck === 'continue') {
    return () => stuck === 'stop';
  }

  if (!seconds) {
    return null;
  }

  let ranFor = 0;
  let askedAt = 0;
  return () => {
    const now = performance.now();
    ranFor = now - askedAt < SAME_SCRIPT_MS ? ranFor + ASKS_EVERY_SECONDS : ASKS_EVERY_SECONDS;
    askedAt = now;
    return ranFor >= seconds;
  };
}

/** fscommand(): the player's onFSCommand, Ruffle's listeners and the page's <id>_DoFSCommand. */
function fsCommand(player: ReflashedPlayer, command: string, args: string): void {
  const pageFunction = pageFsCommand([player.getAttribute('name'), player.id]);

  for (const listener of [player.onFSCommand, ...(player._fs ?? []), pageFunction]) {
    if (typeof listener === 'function') {
      listener.call(player, command, args);
    }
  }
}
