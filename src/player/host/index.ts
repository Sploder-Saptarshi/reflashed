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
import { createInput } from './page/input';
import { readMenu } from './page/menu';
import { createSystem } from './page/system';
import { createRunLoop } from './run-loop';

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
  const http = createHttp(context);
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

  const env: HostImports = {};
  for (const part of [
    createRuntime(context, stats),
    createCodePages(context),
    createLocale(context),
    createTimeZone(context),
    createImages(context),
    createText(context),
    http,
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
  ]) {
    Object.assign(env, part.imports);
  }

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
      jit,
      http,
    ]) {
      part.close();
    }
  };

  const { frame } = createRunLoop(context, input, storage, threads);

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
    callFunction: externalInterface.callFunction,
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
    memoryBytes: () => memory.buffer.byteLength,
  };
}

export type FlashHost = ReturnType<typeof createHost>;
