// The ActionScript 3 JIT (reflashed/jit): each method it compiles is a small wasm module on the player's memory, table
// and stack. Its function goes into the table, and the index there is the method's entry point.

import { errorMessage, type HostContext, type HostImports } from './context';
import { mergeModules } from './wasm-merge';

// Browsers give every wasm module its own pages of executable memory, and Firefox has room for some 16,000 modules
// (fewer once optimized code joins in): too few for a large game, whose methods would then stay in AIR's interpreter.
// So this many methods, or bytes, are compiled again as one module, which takes over their places in the table; the
// single modules are then garbage.
const BATCH_METHODS = 256;
const BATCH_BYTES = 4 << 20;

export function createJit({ memory, options, log }: HostContext) {
  /** n: methods compiled; modules: how many there are of them now. */
  const stats = { n: 0, rejected: 0, merged: 0, modules: 0 };
  let batch: { index: number; bytes: Uint8Array<ArrayBuffer> }[] = [];
  let batchBytes = 0;

  const instantiate = (bytes: Uint8Array<ArrayBuffer>) => {
    const { memory: m, __indirect_function_table: t, __stack_pointer: sp, __c_longjmp: lj } = memory.exports;
    const module = options.compile ? options.compile(bytes) : new WebAssembly.Module(bytes);

    // TypeScript's types do not know that a tag can be imported
    const imports = { e: { m, t, sp, lj } } as unknown as WebAssembly.Imports;
    return new WebAssembly.Instance(module, imports).exports;
  };

  const mergeBatch = () => {
    const methods = batch;
    batch = [];
    batchBytes = 0;
    if (methods.length < 2) {
      return;
    }

    try {
      const merged = instantiate(mergeModules(methods.map(({ bytes }) => bytes)));
      methods.forEach(({ index }, i) => memory.exports.__indirect_function_table.set(index, merged['f' + i]));
      stats.merged += methods.length;
      stats.modules -= methods.length - 1;
    } catch (e) {
      log(`[jit] merging ${methods.length} methods failed, they keep their own modules: ${errorMessage(e)}`);
    }
  };

  const compile = (bytes: Uint8Array<ArrayBuffer>) => {
    try {
      return instantiate(bytes).f;
    } catch (e) {
      if (batch.length < 2) {
        throw e;
      }

      // out of room, perhaps: again with fewer modules
      mergeBatch();
      return instantiate(bytes).f;
    }
  };

  const imports: HostImports = {
    host_jit_compile: (at: number, length: number) => {
      try {
        const bytes = memory.copy(at, length);
        const method = compile(bytes);
        const index = memory.exports.__indirect_function_table.grow(1);

        memory.exports.__indirect_function_table.set(index, method);
        stats.n++;
        stats.modules++;

        batch.push({ index, bytes });
        batchBytes += length;
        if (batch.length >= BATCH_METHODS || batchBytes >= BATCH_BYTES) {
          mergeBatch();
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
