// The ActionScript 3 JIT (native/jit): each method it compiles is a small wasm module on the player's memory, table
// and stack. Its function goes into the table, and the index there is the method's entry point.

import { errorMessage, type HostContext, type HostImports } from '../context';
import { mergeModules } from './wasm-merge';

// Browsers give every wasm module its own pages of executable memory, and Firefox has room for some 16,000 modules
// (fewer once optimized code joins in): too few for a large game, whose methods would then stay in AIR's interpreter.
// So this many methods, or bytes, are compiled again as one module, which takes over their places in the table; the
// single modules are then garbage.
const BATCH_METHODS = 256;
const BATCH_BYTES = 4 << 20;

// Compiling a module costs a browser some 50 µs however small it is, and another instance of one that it has some
// 2 µs. So a small method comes with a second module, the same for all methods of its shape (their large constants and
// field offsets are in a table in memory), which is compiled once and instantiated for each. The module of its own is
// compiled only with its batch; a batch that stays unfilled for IDLE_MS is merged as it is.
const SHAPES = 2000;
const IDLE_MS = 1000;

// Firefox tells every instance that imports a table of each growth, so one growth costs as much as there are instances:
// hundreds of µs with a few thousand, seconds over a burst of new methods. The table grows by this many places at a
// time, which the methods then fill.
const TABLE_STEP = 1024;

export function createJit({ memory, options, log }: HostContext) {
  /** n: methods compiled; modules: how many there are of them now. */
  const stats = { n: 0, rejected: 0, merged: 0, modules: 0 };
  let batch: { index: number; bytes: Uint8Array<ArrayBuffer> }[] = [];
  let batchBytes = 0;

  /** The modules that methods share, by their bytes. */
  const shapes = new Map<string, WebAssembly.Module>();
  let timer = 0;
  let compiled = 0;
  /** The table's places for methods: the next free one, and the end of those grown for them. */
  let place = 0;
  let placesEnd = 0;

  const nextPlace = () => {
    if (place === placesEnd) {
      place = memory.exports.__indirect_function_table.grow(TABLE_STEP);
      placesEnd = place + TABLE_STEP;
    }

    return place++;
  };

  const compileModule = (bytes: Uint8Array<ArrayBuffer>) =>
    options.compile ? options.compile(bytes) : new WebAssembly.Module(bytes);

  /** `k`: the address of a shared module's constants. */
  const instantiate = (module: WebAssembly.Module, k?: number) => {
    const { memory: m, __indirect_function_table: t, __stack_pointer: sp, __c_longjmp: lj } = memory.exports;

    // TypeScript's types do not know that a tag can be imported
    const imports = { e: { m, t, sp, lj, k } } as unknown as WebAssembly.Imports;
    return new WebAssembly.Instance(module, imports).exports;
  };

  const sharedModule = (bytes: Uint8Array<ArrayBuffer>) => {
    const key = String.fromCharCode(...bytes);
    let module = shapes.get(key);
    if (!module) {
      if (shapes.size >= SHAPES) {
        shapes.clear();
      }
      module = compileModule(bytes);
      shapes.set(key, module);
    }

    return module;
  };

  // A batch is compiled in the background: its methods have their code already. A page whose Content-Security-Policy
  // forbids that has options.compile do it in place.
  let inPlace = false;
  const compileInBackground = async (bytes: Uint8Array<ArrayBuffer>) => {
    if (!inPlace) {
      try {
        return await WebAssembly.compile(bytes);
      } catch {
        inPlace = true;
      }
    }

    return compileModule(bytes);
  };

  /** `now`: before this returns, for the room that the single modules take. */
  const mergeBatch = (now = false) => {
    const methods = batch;
    batch = [];
    batchBytes = 0;
    if (!methods.length) {
      return;
    }

    const failed = (e: unknown) =>
      log(`[jit] merging ${methods.length} methods failed, they keep their own modules: ${errorMessage(e)}`);
    const replace = (module: WebAssembly.Module) => {
      const merged = instantiate(module);
      methods.forEach(({ index }, i) => memory.exports.__indirect_function_table.set(index, merged['f' + i]));
      stats.merged += methods.length;
      stats.modules -= methods.length - 1;
    };

    try {
      const bytes = mergeModules(methods.map(({ bytes }) => bytes));
      if (now) {
        replace(compileModule(bytes));
      } else {
        compileInBackground(bytes).then(replace).catch(failed);
      }
    } catch (e) {
      failed(e);
    }
  };

  const mergeWhenIdle = () => {
    timer = 0;
    if (stats.n === compiled) {
      mergeBatch();
    } else if (batch.length) {
      compiled = stats.n;
      timer = window.setTimeout(mergeWhenIdle, IDLE_MS);
    }
  };

  const compile = (
    bytes: Uint8Array<ArrayBuffer>,
    shared: Uint8Array<ArrayBuffer> | null,
    constants: number,
  ) => {
    const make = () =>
      shared ? instantiate(sharedModule(shared), constants).f : instantiate(compileModule(bytes)).f;

    try {
      return make();
    } catch (e) {
      if (!batch.length) {
        throw e;
      }

      // out of room, perhaps: again with fewer modules
      shapes.clear();
      mergeBatch(true);
      return make();
    }
  };

  const imports: HostImports = {
    host_jit_compile: (
      at: number,
      length: number,
      sharedAt: number,
      sharedLength: number,
      constants: number,
    ) => {
      try {
        const bytes = memory.copy(at, length);
        const shared = sharedLength ? memory.copy(sharedAt, sharedLength) : null;
        const method = compile(bytes, shared, constants);
        const index = nextPlace();

        memory.exports.__indirect_function_table.set(index, method);
        stats.n++;
        stats.modules++;

        batch.push({ index, bytes });
        batchBytes += length;
        if (batch.length >= BATCH_METHODS || batchBytes >= BATCH_BYTES) {
          mergeBatch();
        } else if (!timer) {
          compiled = stats.n;
          timer = window.setTimeout(mergeWhenIdle, IDLE_MS);
        }

        return index;
      } catch (e) {
        stats.rejected++;
        log('[jit] wasm rejected: ' + errorMessage(e));
        return 0;
      }
    },
  };

  return { imports, stats };
}
