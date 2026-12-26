// The helper threads of reflashed_mt.wasm (native/platform/threads/helpers.h): web workers that run the same module on the same
// memory, and paint a band of the picture each. The other builds have a memory of their own, and none of this.

import { errorMessage, type HostContext } from '../context';

/** What the module asks for at least, 128 MB (native/build/player.sh). */
const FIRST_PAGES = 2048;
/** 2 GB. A browser without so much room for addresses gets less of it. */
const MOST_PAGES = 32768;
/** helpers.h */
const HELPER_STACK = 1 << 20;
/** With the page's own. More were not measured to help: a picture is soon too small to share out. */
const MOST_THREADS = 4;

interface Start {
  module: WebAssembly.Module;
  memory: WebAssembly.Memory;
  /** The end of its stack, which grows down. */
  stack: number;
  /** Functions the module imports. */
  names: string[];
}

/** A worker's script, as text: it may use nothing from outside itself. */
function helper() {
  const run = async ({ module, memory, stack, names }: Start) => {
    const missing = (name: string) => () => {
      throw new Error(name + ' in a helper thread');
    };

    const env: Record<string, unknown> = { memory };
    for (const name of names) {
      env[name] = /^m_/.test(name)
        ? (Math as unknown as Record<string, unknown>)[name.slice(2)]
        : missing(name);
    }

    env.m_fmod = (a: number, b: number) => a % b;

    const { exports } = await WebAssembly.instantiate(module, { env } as WebAssembly.Imports);
    const { __stack_pointer, reflashed_helper_main, reflashed_helper_failed } = exports as unknown as {
      __stack_pointer: WebAssembly.Global;
      reflashed_helper_main(): void;
      reflashed_helper_failed(): void;
    };

    __stack_pointer.value = stack;
    try {
      reflashed_helper_main();
    } catch (e) {
      __stack_pointer.value = stack;
      reflashed_helper_failed();
      throw e;
    }
  };

  onmessage = ({ data }: MessageEvent<Start>) => {
    run(data).catch((e: Error) => postMessage(e.stack ?? String(e)));
  };
}

const importsOf = (module: WebAssembly.Module, kind: WebAssembly.ImportExportKind) =>
  WebAssembly.Module.imports(module).filter((wanted) => wanted.kind === kind);

/** The memory for a module that shares it; null for one that has its own. */
export function createSharedMemory(module: WebAssembly.Module): WebAssembly.Memory | null {
  if (!importsOf(module, 'memory').length) {
    return null;
  }

  for (let maximum = MOST_PAGES; ; maximum /= 2) {
    try {
      return new WebAssembly.Memory({ initial: FIRST_PAGES, maximum, shared: true });
    } catch (e) {
      if (maximum <= FIRST_PAGES) {
        throw e;
      }
    }
  }
}

export function createHelpers({ memory, log }: HostContext) {
  let workers: Worker[] = [];

  /** Before main(), which counts them. The player does not wait for them: it does itself what no helper has begun. */
  const start = (module: WebAssembly.Module, sharedMemory: WebAssembly.Memory) => {
    const count = Math.min(navigator.hardwareConcurrency || 1, MOST_THREADS) - 1;
    if (count < 1) {
      return;
    }

    const url = URL.createObjectURL(new Blob([`(${helper})()`], { type: 'text/javascript' }));
    try {
      for (let i = 0; i < count; i++) {
        const worker = new Worker(url, { name: 'reflashed-helper' });
        worker.onmessage = ({ data }) => log('helper thread stopped: ' + data);
        // without one there is only less help: a Content-Security-Policy may forbid it
        worker.onerror = (e) => log('no helper thread: ' + (e.message || 'it was not allowed'));
        workers.push(worker);
      }
    } catch (e) {
      log('no helper threads: ' + errorMessage(e));
    } finally {
      URL.revokeObjectURL(url);
    }

    const stacks: number = memory.exports.reflashed_expect_helpers(workers.length);
    if (!stacks) {
      close();
      return;
    }

    const names = importsOf(module, 'function').map(({ name }) => name);
    workers.forEach((worker, i) =>
      worker.postMessage({
        module,
        memory: sharedMemory,
        stack: stacks + (i + 1) * HELPER_STACK,
        names,
      } satisfies Start),
    );
  };

  const close = () => {
    workers.forEach((worker) => worker.terminate());
    workers = [];
  };

  return { start, close, count: () => workers.length };
}
