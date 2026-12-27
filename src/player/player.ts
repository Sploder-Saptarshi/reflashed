// One movie on a canvas: reflashed.wasm, the page's side of it (host/), and what the visitor does with it.

import { Cleanup } from '../common/cleanup';
import { fetchBytesSync } from '../common/fetch-sync';
import { pageFsCommand } from '../common/fs-command';
import { isTransparent } from '../common/wmode';
import { WINDOW_HOST_ID } from '../windows/ids';
import { createFrameLoop } from './frame-loop';
import { createHost, type HostOptions } from './host';
import { createGamepad } from './input/gamepad';
import { createKeyboard } from './input/keyboard';
import { listenToPointer } from './input/pointer';
import type { FlashPlayer, OpenUrl, PlayerOptions } from './options';
import { localStorageOrNull, openAddress, topAddress } from './page/environment';
import { download, showFileDialog } from './page/file-dialog';
import { createFullScreen } from './page/full-screen';
import { createMovieMenu } from './page/movie-menu';
import { printPicture } from './page/print';
import type { SettingsPanel } from './settings-panel';
import { createStage } from './stage';
import { createFontTables } from './text/fonts';

/** Frames until Print...'s picture is taken: its new size makes a still movie draw again first. */
const FRAMES_TO_PRINT = 3;
const DEFAULT_STACK_LINES = 24;

const withoutQuery = (url: string) => url.split(/[?#]/)[0];

function createGraphics(canvas: HTMLCanvasElement, { params, test }: PlayerOptions): WebGL2RenderingContext {
  const gl = canvas.getContext('webgl2', {
    antialias: false,
    depth: false,
    stencil: false,
    // the page shows through
    alpha: isTransparent(params?.wmode?.trim()),
    preserveDrawingBuffer: !!test,
  });

  if (!gl) {
    throw new Error('WebGL2 is not available');
  }

  return gl;
}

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
      const listener = onFSCommand ?? pageFsCommand(objectId);
      if (typeof listener === 'function') {
        listener(command, args);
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

/** Starts a movie; the player it gives is running. */
export async function start(
  canvas: HTMLCanvasElement,
  options: PlayerOptions,
  settings: SettingsPanel,
): Promise<FlashPlayer> {
  const log = options.log ?? ((text: string) => console.log(text));
  const cleanup = new Cleanup();
  const player = Object.assign(options.player ?? {}, {
    canvas,
    startOpts: options,
    frames: 0,
    busyMs: 0,
    ready: false,
    running: true,
    error: null,
  }) as FlashPlayer;

  const gl = createGraphics(canvas, options);
  const stage = createStage(canvas, options);
  const assets = options.assets || location.href;
  const swfUrl = options.swfUrl || location.href;
  const swfName = (options.name || withoutQuery(swfUrl).split('/').pop() || 'movie.swf').replace(
    /[^\w.-]/g,
    '_',
  );

  player.gl = gl;
  player.dpr = stage.scale;
  const isRunning = () => player.running && !player.error;

  // ---- the player

  const parameters = () => pageParameters(options, swfUrl);
  const fetchNextToMovie = (relativeUrl: string) => {
    try {
      return fetchBytesSync(new URL(relativeUrl, swfUrl).href);
    } catch {
      return null;
    }
  };

  const { swfAgain } = options;
  const host = createHost({
    ...options,
    ...visitorsChoices(player, options, swfUrl, settings),
    canvas,
    gl,
    log,
    screen: stage.initialSize,

    swfName,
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
    openURL: options.openURL ?? (options.confirmURL ? openWhenConfirmed : openAddress),
    fscommand: createFsCommand(player, options),
    // in the tests nobody clicked
    fullscreen: (on) => !options.projector && setFullScreen(on),
    textInput: (on) => keyboard.inputMethod.setOn(on),

    store: options.store === undefined ? localStorageOrNull() : options.store,
    storeKey: withoutQuery(swfUrl),
    saveFile: download,
    fileDialog: options.fileDialog ?? showFileDialog,
  });
  player.host = host;

  /**
   * Lets go of what a player holds, on stop() and when it fails to start. The WebGL context goes at once: a page that
   * loads movie after movie stays under the browser's limit. The rest is freed when nothing refers to the player any
   * more.
   */
  const release = () => {
    player.running = false;
    player.stopped = true;
    settings.closeFor(player);
    cleanup.run();
    host.close();
    gl.getExtension('WEBGL_lose_context')?.loseContext();
  };

  // ---- input

  /**
   * The Settings panel is up, and this is not its own movie: it is beside the canvas, in an element's shadow root too.
   */
  const isCovered = () => {
    const root = canvas.getRootNode() as Partial<Document | ShadowRoot>;
    const panel = (root.getElementById ? (root as Document) : document).getElementById(WINDOW_HOST_ID);
    return !!panel && !(options.keys instanceof Node && panel.contains(options.keys));
  };

  const keyboard = createKeyboard(
    {
      host,
      canvas,
      target: options.keys ?? window,
      isBlocked: () => !!player.stopped || menu.isOpen() || isCovered(),
    },
    cleanup,
  );

  let framesToPrint = 0;
  const menu = createMovieMenu({
    player,
    settings,
    host,
    focus: keyboard.inputMethod.focus,
    print: () => {
      framesToPrint = FRAMES_TO_PRINT;
      player.resize();
    },
  });

  listenToPointer(
    {
      host,
      canvas,
      stage,
      inputMethod: keyboard.inputMethod,
      scrollsPage: options.wheel === 'page',
      isMenuOpen: menu.isOpen,
      showMenu: options.menu === false ? undefined : menu.show,
    },
    cleanup,
  );

  const pollGamepad = options.gamepad && createGamepad(options.gamepad, keyboard.press);

  const setFullScreen = createFullScreen(
    {
      host,
      target: options.fullscreenElement ?? canvas,
      isRunning,
      onChange: (on) => {
        if (!options.fullscreenElement) {
          stage.setCanvasFullScreen(on);
          player.resize();
        }
      },
    },
    cleanup,
  );

  // ---- the start

  try {
    const swf = options.swf instanceof Uint8Array ? options.swf : new Uint8Array(options.swf!);
    // while the player compiles
    const prepared = Promise.all([host.captureReady(), host.prepareFor(swf)]);
    // it is awaited below, unless something fails first
    prepared.catch(() => {});
    const { wasm } = options;
    const module = wasm instanceof WebAssembly.Module ? wasm : await WebAssembly.compile(wasm);
    const instance = await host.instantiate(module);
    player.exports = instance.exports as FlashPlayer['exports'];
    if (options.glLog) {
      host.stats().log = [];
    }

    host.load(swfName, swf);
    if (swfAgain) {
      options.swf = null;
    }

    await prepared;
    log('main -> ' + host.boot());
    player.ready = true;
    if (options.volume !== undefined) {
      host.setVolume(options.volume);
    }
  } catch (e) {
    release();
    throw e;
  }

  // ---- its frames

  const onError = (error: Error) => {
    if (!isRunning()) {
      return;
    }

    player.error = error.message;
    log('stopped: ' + error.message);
    if (options.stack && error.stack) {
      const lines = options.stack > 1 ? options.stack : DEFAULT_STACK_LINES;
      log(error.stack.split('\n').slice(0, lines).join('\n'));
    }

    host.logLastMessages();
    options.onError?.(error);
  };

  const frameLoop = createFrameLoop(
    {
      host,
      isRunning,
      beforeTurn: () => {
        if (options.frameRate) {
          player.exports.reflashed_page_rate(Number(options.frameRate));
        }

        pollGamepad?.();
      },
      onFrame: (isVisible) => {
        player.frames++;
        if (!isVisible) {
          return;
        }

        options.onFrame?.();
        // the picture can only be read in the frame that drew it
        if (framesToPrint && --framesToPrint === 0) {
          printPicture(canvas.toDataURL());
        }
      },
      afterTurn: () => {
        if (player.quit) {
          player.stop();
        }

        return !player.stopped;
      },
      onBusy: (milliseconds) => {
        player.busyMs += milliseconds;
      },
      onError,
    },
    cleanup,
  );

  // ---- what the page can do with it

  player.resize = () => host.input.resize(...stage.place());
  player.setVolume = host.setVolume;
  player.cmd = (name, argument) => host.commands.run(name, argument);
  player.call = host.commands.callMethod;
  player.press = keyboard.press;

  player.pause = () => {
    player.running = false;
  };

  player.resume = () => {
    if (!player.stopped && !player.running) {
      player.running = true;
      frameLoop.start();
    }
  };

  // for good
  player.stop = () => {
    if (!player.stopped) {
      release();
    }
  };

  frameLoop.start();
  return player;
}
