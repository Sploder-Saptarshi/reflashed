// The page's side of the player: everything it imports from JavaScript, and what the page does with it.
// Each file here is one subject; a create...() function gives its imports and, where there is more to do, methods.

import { Gles } from '../../gl/gles';
import { createCapture } from '../capture';
import { HostContext, type HostImports } from './context';
import { createImages } from './drawing/images';
import { createText } from './drawing/text';
import { createHelpers, createSharedMemory } from './engine/helpers';
import { createJit } from './engine/jit';
import { createRuntime, missingImports } from './engine/runtime';
import { createThreads } from './engine/threads';
import { createFiles } from './files/app-bundle';
import { createStorage } from './files/storage';
import type { HostOptions } from './host-options';
import { createCodePages } from './language/code-pages';
import { createLocale } from './language/locale';
import { createTimeZone } from './language/time-zone';
import { createAudio } from './media/audio';
import { createVideoDecoder } from './media/video-decoder';
import { createVideoEncoder } from './media/video-encoder';
import { createHttp } from './network/http';
import { createLocalConnection } from './network/local-connection';
import { createSockets } from './network/sockets';
import { createCommands } from './page/commands';
import { createCursor } from './page/cursor';
import { createExternalInterface } from './page/external-interface';
import { createInput, type PlayerCall } from './page/input';
import { readMenu } from './page/menu';
import { createSystem } from './page/system';

export type { HostOptions } from './host-options';
export type { Menu, MenuItem } from './page/menu';

/** Milliseconds the movie waits for the list of cameras and microphones. */
const DEVICES_PATIENCE = 300;

/** Exports that run ActionScript, which the page calls itself: they cannot wait for a worker. */
const DIRECT_CALLS = [
  'reflashed_ei_callin',
  'reflashed_player_cmd',
  'reflashed_file_dialog_done',
  'reflashed_storage_answer',
];

export function createHost(options: HostOptions) {
  const context = new HostContext(options);
  const { memory, log } = context;
  const stats = () => context.gl.stats;

  const threads = createThreads(context);
  const input = createInput(context, () => readMenu(context));
  const files = createFiles(context);
  const storage = createStorage(context, files);
  const system = createSystem(context);
  const cursor = createCursor(context);
  const externalInterface = createExternalInterface(context);
  const helpers = createHelpers(context);
  const jit = createJit(context);
  const audio = createAudio(context, stats);
  const videoDecoder = createVideoDecoder(context);
  const videoEncoder = createVideoEncoder(context);
  const sockets = createSockets(context);
  const capture = createCapture(context);
  const commands = createCommands(context, () => !context.closed && !threads.failure);

  const graphics: HostImports = {
    host_gl: (call: number, args: number) => context.gl.call(call, args),
    host_gl_drawable: (width: number, height: number) => context.gl.drawable(width, height),
    host_gl_present: () => context.gl.present(),
  };

  const env: HostImports = Object.assign(
    {},
    ...[
      createRuntime(context, stats),
      createCodePages(context),
      createLocale(context),
      createTimeZone(context),
      createImages(context),
      createText(context),
      createHttp(context),
      createLocalConnection(context),
      { imports: graphics },
      threads,
      input,
      files,
      storage,
      system,
      cursor,
      externalInterface,
      jit,
      audio,
      videoDecoder,
      videoEncoder,
      sockets,
      capture,
    ].map((part) => part.imports),
  );

  /** Connects the player, once it is compiled. */
  const attach = (instance: WebAssembly.Instance) => {
    const exports = { ...instance.exports } as typeof memory.exports;
    memory.exports = exports;
    for (const name of DIRECT_CALLS) {
      exports[name] = threads.withoutWaiting(exports[name]);
    }

    const setFlag = (
      name: 'reflashed_jit_enabled' | 'reflashed_jit_trace' | 'objc_trace' | 'fw_vfs_trace',
      value: number,
    ) => {
      memory.int32(exports[name].value)[0] = value;
    };

    if (options.jit === false) {
      setFlag('reflashed_jit_enabled', 0);
    }

    if (options.jitTrace) {
      setFlag('reflashed_jit_trace', options.jitTrace);
    }

    if (options.trace) {
      setFlag('objc_trace', Number(options.trace) || 1);
    }

    if (options.vfsTrace) {
      setFlag('fw_vfs_trace', 1);
    }

    if (options.asTrace) {
      memory.bytes[exports.reflashed_astrace.value] = 1;
    }

    context.gl = new Gles(options.gl, options.canvas, memory, options.sigs);
  };

  const imports = { env: missingImports(context, env) } as unknown as WebAssembly.Imports;
  let startHelpers = () => {};

  /** Makes the player from its module. */
  const instantiate = async (module: WebAssembly.Module): Promise<WebAssembly.Instance> => {
    const sharedMemory = createSharedMemory(module);
    if (sharedMemory) {
      imports.env.memory = sharedMemory;
      startHelpers = () => helpers.start(module, sharedMemory);
    }

    const instance = await WebAssembly.instantiate(module, imports);
    attach(instance);
    return instance;
  };

  /** The movie, and what earlier visits left. */
  const load = (name: string, swf: Uint8Array) => {
    files.addBundle(name, swf);
    storage.restore();
  };

  /** Runs the app's main(). */
  const boot = (): number => {
    const { exports } = memory;
    exports.__wasm_call_ctors();
    startHelpers();
    exports.objc_run_loads();

    const name = memory.allocateString('AIRApp');
    const argv: number = exports.malloc(8);
    memory.uint32(argv, 2).set([name, 0]);
    return exports.main(1, argv);
  };

  /**
   * One turn of the app's run loop, as the calls into the player that make it up: what the visitor did, timers and
   * sources, and the picture.
   */
  function* turn(timersOnly: boolean): Generator<PlayerCall, number, number> {
    if (!timersOnly) {
      yield* input.deliver();
    }

    yield ['fw_tick'];
    if (timersOnly) {
      return 0;
    }

    const result = yield ['fw_display_tick', context.now / 1000];
    storage.save();
    return result;
  }

  const runTurn = (timersOnly: boolean): number => {
    const calls = turn(timersOnly);
    let step = calls.next();
    while (!step.done) {
      const [name, ...args] = step.value;
      step = calls.next(memory.exports[name](...args));
    }

    return step.value;
  };

  const runWaitingTurn = (timersOnly: boolean): Promise<number> =>
    threads.runMain(async () => {
      const calls = turn(timersOnly);
      let step = calls.next();
      while (!step.done) {
        const [name, ...args] = step.value;
        step = calls.next(await threads.callAndWait(name, args));
      }

      if (!timersOnly && stats().presents > 0) {
        threads.countFrame();
      }

      return step.value;
    });

  threads.setMainTimers(() => runWaitingTurn(true));

  /** One turn. A promise when the movie may have workers; it does nothing while the last turn still waits for one. */
  const frame = (timersOnly = false): number | Promise<number> | undefined => {
    if (!threads.mayWait()) {
      return runTurn(timersOnly);
    }

    return threads.isMainRunning ? undefined : runWaitingTurn(timersOnly);
  };

  /** The player's last Objective-C calls, for the log of a crash. */
  const logLastMessages = () => {
    try {
      memory.exports.objc_debug_last();
    } catch {
      // it is broken: nothing to be had
    }
  };

  /**
   * The player has stopped for good; another movie may take its place. Nothing the browser keeps alive (a port or
   * timer with a handler) may point here afterwards: it would hold the wasm memory.
   */
  const close = () => {
    context.closed = true;
    for (const part of [
      audio,
      externalInterface,
      cursor,
      threads,
      helpers,
      capture,
      sockets,
      videoDecoder,
      videoEncoder,
    ]) {
      part.close();
    }
  };

  return {
    imports,
    instantiate,
    load,
    boot,
    frame,
    close,
    log,
    logLastMessages,

    input,
    commands,
    capture,
    /** Resolves when the page's cameras and microphones are known, or it has taken too long. */
    captureReady: () =>
      Promise.race([capture.ready, new Promise((resolve) => setTimeout(resolve, DEVICES_PATIENCE))]),

    prepareFor: threads.prepareFor,

    isFullScreen: system.isFullScreen,
    getClipboard: system.getClipboard,
    setClipboard: system.setClipboard,
    setVolume: audio.setVolume,
    setOnSound: audio.setOnSound,

    stats,
    jitStats: jit.stats,
    videoStats: videoDecoder.stats,
    /** Threads that paint beside the page's. */
    helperCount: helpers.count,
    memoryBytes: () => memory.buffer.byteLength,
  };
}

export type FlashHost = ReturnType<typeof createHost>;
