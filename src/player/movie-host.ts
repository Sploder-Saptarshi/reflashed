// Makes the host of one movie (host/) from the player's options: what the page allows it and does for it.

import { fetchBytesSync } from '../common/fetch-sync';
import { pageFsCommand } from '../common/fs-command';
import { createHost, type HostOptions } from './host';
import type { FlashPlayer, OpenUrl, PlayerOptions } from './options';
import { localStorageOrNull, openAddress, topAddress } from './page/environment';
import { download, showFileDialog } from './page/file-dialog';
import type { SettingsPanel } from './settings-panel';
import { createFontTables } from './text/fonts';

const withoutQuery = (url: string) => url.split(/[?#]/)[0];

/** The HTML parameters and the like, in the order of PageParameter in platform/page/page.h. */
function pageParameters(options: PlayerOptions, swfUrl: string): string[] {
  const { params = {}, baseUrl, projector } = options;
  const isAllowed = (value?: string) => (projector ? 'true' : value);

  // '.': relative to the movie, which is what none means to the player
  let base = params.base;
  if (base === '.') {
    base = '';
  } else if (base) {
    base = new URL(base.replace(/\/?$/, '/'), baseUrl || swfUrl).href;
  }

  const values = [
    options.pageUrl || location.href,
    topAddress(),
    options.allowScriptAccess,
    options.allowNetworking,
    isAllowed(options.allowFullScreen),
    isAllowed(options.allowFullScreenInteractive),
    isAllowed(''),
    params.scale,
    params.salign,
    params.bgcolor,
    params.menu,
    params.wmode,
    params.base === '.' ? '' : base || baseUrl,
    base,
    params.play,
    params.loop,
    options.quality,
    params.forceScale ? '1' : '',
    params.forceAlign ? '1' : '',
    options.scriptSeconds,
    options.playerVersion,
  ];

  return values.map((value) => String(value ?? ''));
}

const openWhenConfirmed: OpenUrl = (url, ...rest) => {
  if (window.confirm('This Flash movie wants to open\n' + url)) {
    openAddress(url, ...rest);
  }
};

/** fscommand(): the page's function <id>_DoFSCommand. The projector itself knows "quit". */
function createFsCommand(player: FlashPlayer, { onFSCommand, objectId }: PlayerOptions) {
  return (command: string, args: string, isProjectors: boolean) => {
    if (isProjectors) {
      player.quit ||= command.toLowerCase() === 'quit';
      return;
    }

    setTimeout(() => {
      const listener = onFSCommand ?? pageFsCommand([objectId]);
      if (typeof listener === 'function') {
        (listener as NonNullable<PlayerOptions['onFSCommand']>)(command, args);
      }
    });
  };
}

function createTextMeasure(): HostOptions['textWidth'] {
  const context = document.createElement('canvas').getContext('2d')!;
  return (font, size, text) => {
    context.font = `${size}px ${font || 'sans-serif'}`;
    return context.measureText(text).width;
  };
}

/** What the Settings panel decides, where the page does not. */
function visitorsChoices(
  player: FlashPlayer,
  options: PlayerOptions,
  swfUrl: string,
  settings: SettingsPanel,
) {
  return {
    hwVideo: options.hwVideo ?? (settings.playerSetting('safefullscreen') ? false : undefined),
    setting: (name) => settings.playerSetting(name),
    storageLimit: options.storageLimit ?? settings.limitBytes,
    storageRequest: options.storageRequest ?? ((request) => void settings.requestStorage(player, request)),
    privacy: options.privacy ?? (() => settings.privacy(swfUrl)),
    askPrivacy:
      options.privacyRequest ??
      ((answer) => {
        if (player.stopped) {
          answer(false);
        } else {
          void settings.requestPrivacy(player, answer);
        }
      }),
    showSettings: (panel) => {
      if (!player.stopped) {
        void settings.show(player, panel);
      }
    },
  } satisfies Partial<HostOptions>;
}

/**
 * What the player itself hands the host. `fullscreen` and `textInput` lead to parts made after the host, so they are
 * called only once the movie runs. `screen` is the stage's size at the start.
 */
export type FromPlayer = Pick<HostOptions, 'screen' | 'swfName' | 'fullscreen' | 'textInput'> & {
  log: (text: string) => void;
};

export function createMovieHost(
  player: FlashPlayer,
  options: PlayerOptions,
  settings: SettingsPanel,
  fromPlayer: FromPlayer,
) {
  const { canvas, gl } = player;
  const { log } = fromPlayer;
  const assets = options.assets || location.href;
  const swfUrl = options.swfUrl || location.href;
  const parameters = () => pageParameters(options, swfUrl);
  const fetchNextToMovie = (relativeUrl: string) => {
    try {
      return fetchBytesSync(new URL(relativeUrl, swfUrl).href);
    } catch {
      return null;
    }
  };

  const { swfAgain } = options;
  const open = options.openURL ?? (options.confirmURL ? openWhenConfirmed : openAddress);
  return createHost({
    ...options,
    ...visitorsChoices(player, options, swfUrl, settings),
    ...fromPlayer,
    canvas,
    gl,

    swfUrl: options.appSandbox ? undefined : swfUrl,
    swfAgain: swfAgain ? () => fetchBytesSync(swfAgain) : undefined,
    fetchSync: options.fetchSync ?? fetchNextToMovie,

    fontTables: createFontTables({
      assets,
      readAsset: options.assetSync,
      own: options.fonts,
      log,
      logFonts: options.fontLog,
    }),
    textWidth: createTextMeasure(),

    eiTarget: options.eiTarget ?? player,
    pageParam: (which) => parameters()[which] ?? '',
    openURL: (url, ...rest) => open(options.replaceUrl?.(url) ?? url, ...rest),
    fscommand: createFsCommand(player, options),

    store: options.store === undefined ? localStorageOrNull() : options.store,
    storeKey: withoutQuery(swfUrl),
    saveFile: download,
    fileDialog: options.fileDialog ?? showFileDialog,
  });
}

/** The name of the movie's file in the app bundle. */
export function movieName({ name, swfUrl }: PlayerOptions): string {
  const url = withoutQuery(swfUrl || location.href);
  return (name || url.split('/').pop() || 'movie.swf').replace(/[^\w.-]/g, '_');
}
