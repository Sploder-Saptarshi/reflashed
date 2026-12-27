// One movie on a canvas: reflashed.wasm, the page's side of it (host/), and what the visitor does with it.

import { Cleanup } from '../common/cleanup';
import { isTransparent } from '../common/wmode';
import { WINDOW_HOST_ID } from '../windows/ids';
import { createFrameLoop, type FrameLoop } from './frame-loop';
import type { FlashHost } from './host';
import { createGamepad } from './input/gamepad';
import { createKeyboard, type Keyboard } from './input/keyboard';
import { listenToPointer } from './input/pointer';
import { createMovieHost, movieName } from './movie-host';
import type { FlashPlayer, PlayerOptions } from './options';
import { createFullScreen } from './page/full-screen';
import { createMovieMenu } from './page/movie-menu';
import { createPrinter, type Printer } from './page/print';
import type { SettingsPanel } from './settings-panel';
import { createStage, type Stage } from './stage';

const DEFAULT_STACK_LINES = 24;

/** Whether it runs: not paused, stopped or failed. */
const runs = (player: FlashPlayer) => () => player.running && !player.error;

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

/** What the visitor does with the movie: keys, pointer, menu, gamepad, full screen. */
function listenToVisitor(
  player: FlashPlayer,
  settings: SettingsPanel,
  host: FlashHost,
  stage: Stage,
  printer: Printer,
  cleanup: Cleanup,
) {
  const { canvas, startOpts: options } = player;

  /**
   * The Settings panel is up, and this is not its own movie: it is beside the canvas, in an element's shadow root too.
   */
  const isCovered = () => {
    const root = canvas.getRootNode() as Partial<Document | ShadowRoot>;
    const panel = (root.getElementById ? (root as Document) : document).getElementById(WINDOW_HOST_ID);
    return !!panel && !(options.keys && 'nodeType' in options.keys && panel.contains(options.keys as Node));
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

  const menu = createMovieMenu({
    player,
    settings,
    host,
    focus: keyboard.inputMethod.focus,
    print: printer.print,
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
      isRunning: runs(player),
      onChange: (on) => {
        if (!options.fullscreenElement) {
          stage.setCanvasFullScreen(on);
          player.resize();
        }
      },
    },
    cleanup,
  );

  return { keyboard, pollGamepad, setFullScreen };
}

/** Compiles the player and puts the movie into it: all that main() waits for. */
async function loadMovie(player: FlashPlayer, host: FlashHost, swfName: string) {
  const options = player.startOpts;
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
  if (options.swfAgain) {
    options.swf = null;
  }

  await prepared;
}

/** Runs the app's main(). */
function bootMovie(player: FlashPlayer, host: FlashHost, log: (text: string) => void) {
  const { volume } = player.startOpts;
  log('main -> ' + host.boot());
  player.ready = true;
  if (volume !== undefined) {
    host.setVolume(volume);
  }
}

/** The movie's frames, until it stops or fails. */
function createFrames(
  player: FlashPlayer,
  host: FlashHost,
  stage: Stage,
  log: (text: string) => void,
  pollGamepad: (() => void) | undefined,
  printer: Printer,
  cleanup: Cleanup,
): FrameLoop {
  const options = player.startOpts;
  const isRunning = runs(player);
  let isMovieThere = false;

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

  return createFrameLoop(
    {
      host,
      isRunning,
      beforeTurn: () => {
        if (options.frameRate) {
          player.exports.reflashed_page_rate(Number(options.frameRate));
        }

        isMovieThere ||= options.onMovie?.() ?? true;
        pollGamepad?.();
      },
      onFrame: (isVisible) => {
        if (stage.isRescaled()) {
          player.resize();
        }

        player.frames++;
        if (!isVisible) {
          return;
        }

        options.onFrame?.();
        printer.drawn();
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
}

/** What the page can do with the movie. `release` is stop()'s, once. */
function addPageMethods(
  player: FlashPlayer,
  host: FlashHost,
  stage: Stage,
  press: Keyboard['press'],
  frameLoop: FrameLoop,
  release: () => void,
) {
  player.resize = () => {
    host.input.resize(...stage.place());
    player.dpr = stage.scale;
  };
  player.setVolume = host.setVolume;
  player.cmd = (name, argument) => host.commands.run(name, argument);
  player.call = host.commands.callMethod;
  player.callFunction = host.callFunction;
  player.press = press;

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
  const swfName = movieName(options);
  player.gl = gl;
  player.dpr = stage.scale;

  const host = createMovieHost(player, options, settings, {
    log,
    screen: stage.initialSize,
    swfName,
    // in the tests nobody clicked
    fullscreen: (on) => !options.projector && visitor.setFullScreen(on),
    textInput: (on) => visitor.keyboard.inputMethod.setOn(on),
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

  const printer = createPrinter(player);
  const visitor = listenToVisitor(player, settings, host, stage, printer, cleanup);

  try {
    await loadMovie(player, host, swfName);
    bootMovie(player, host, log);
  } catch (e) {
    release();
    throw e;
  }

  const frameLoop = createFrames(player, host, stage, log, visitor.pollGamepad, printer, cleanup);
  addPageMethods(player, host, stage, visitor.keyboard.press, frameLoop, release);
  frameLoop.start();
  return player;
}
