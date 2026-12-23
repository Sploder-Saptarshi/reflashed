// Parts of the native player as WebAssembly modules of their own: sources of native/platform, linked with objects of AIR's
// that the native build made (<W>/objects). AIR's version of a function that native/platform replaces is called air_orig_<name>
// (native/retarget/ir-patches.txt), so both can run on the same data.

import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fromRoot, WORK } from '../../scripts/paths';

const COMPILER_FLAGS = [
  '--target=wasm32',
  '-O2',
  '-mbulk-memory',
  '-msimd128',
  '-mnontrapping-fptoint',
  '-msign-ext',
  '-ffreestanding',
  '-fno-builtin-malloc',
  '-nostdlib',
];
const PAGE = 65536;

export const nativeObject = (name: string) => path.join(WORK, 'objects', `${name}.o`);

/** Why the tests cannot run, or false. */
export const isMissing = existsSync(path.join(WORK, 'objects')) ? false : `no native build in ${WORK}`;

export interface Parts {
  /** Files of native/platform. */
  sources: string[];
  /** Modules of AIR's. */
  objects: string[];
  exports?: string[];
  /** Megabytes. */
  memory?: number;
}

type NativeFunction = (...args: number[]) => number;

export function link({ sources, objects, exports, memory = 64 }: Parts): WebAssembly.Module {
  const folder = mkdtempSync(path.join(tmpdir(), 'reflashed-native-'));
  try {
    const compiled = sources.map((source) => {
      const object = path.join(folder, `${path.basename(source)}.o`);
      execFileSync('clang', [...COMPILER_FLAGS, '-c', fromRoot('native/platform', source), '-o', object]);
      return object;
    });

    const linked = path.join(folder, 'linked.wasm');
    execFileSync('wasm-ld', [
      '--no-entry',
      '--allow-undefined',
      ...(exports ? [...exports, '__heap_base'].map((name) => `--export=${name}`) : ['--export-all']),
      `--initial-memory=${memory * 1024 * 1024}`,
      ...compiled,
      ...objects.map(nativeObject),
      '-o',
      linked,
    ]);
    return new WebAssembly.Module(readFileSync(linked));
  } finally {
    rmSync(folder, { recursive: true, force: true });
  }
}

type Imports = Record<string, (...args: number[]) => number | bigint | void>;

/** A running module with a simple heap: what is allocated stays, until reset(). */
export class NativeModule {
  readonly memory: WebAssembly.Memory;
  readonly heapBase: number;
  private readonly instance: WebAssembly.Instance;
  private heap: number;

  /** What the module imports and `imports` does not have must not be called, unless `isLenient`. */
  constructor(module: WebAssembly.Module, imports: Imports = {}, isLenient = false) {
    const env: Imports = {
      malloc: (size) => this.allocate(size),
      free: () => {},
      memset: (start, value, size) => {
        this.bytes().fill(value, start, start + size);
        return start;
      },
      memcpy: (target, source, size) => {
        this.bytes().copyWithin(target, source, source + size);
        return target;
      },
      memmove: (target, source, size) => {
        this.bytes().copyWithin(target, source, source + size);
        return target;
      },
      ...imports,
    };

    const all: WebAssembly.Imports = {};
    for (const { module: from, name, kind } of WebAssembly.Module.imports(module)) {
      const unknown = () => {
        if (!isLenient) {
          throw new Error(`called ${name}`);
        }

        return 0;
      };
      (all[from] ??= {})[name] =
        (kind as string) === 'tag'
          ? (new WebAssembly.Tag({ parameters: ['i32'] }) as unknown as WebAssembly.ImportValue)
          : kind === 'global'
            ? new WebAssembly.Global({ value: 'i32', mutable: true }, 0)
            : (env[name] ?? unknown);
    }

    this.instance = new WebAssembly.Instance(module, all);
    this.memory = this.instance.exports.memory as WebAssembly.Memory;
    this.heapBase = (this.address('__heap_base') + 63) & ~63;
    this.heap = this.heapBase;
  }

  /** The names of all exports. */
  names = () => Object.keys(this.instance.exports);
  call = (name: string) => this.instance.exports[name] as NativeFunction;
  address = (name: string): number => (this.instance.exports[name] as WebAssembly.Global).value;
  bytes = () => new Uint8Array(this.memory.buffer);
  words = () => new Uint32Array(this.memory.buffer);

  /** Memory of zeros, as the heap was never used before. */
  allocate(size: number): number {
    const start = this.heap;
    this.heap += (size + 31) & ~15;
    const missing = this.heap - this.memory.buffer.byteLength;
    if (missing > 0) {
      this.memory.grow(Math.ceil(missing / PAGE) + 64);
    }

    return start;
  }

  /** What is allocated from now on begins here. */
  reset(start = this.heapBase): void {
    this.heap = (start + 63) & ~63;
  }
}

/** With BENCH=1: prints the time of a call, the best of some. */
export function bench(name: string, run: () => void, times = 8): void {
  if (!process.env.BENCH) {
    return;
  }

  let best = Infinity;
  for (let i = 0; i < times; i++) {
    const start = performance.now();
    run();
    best = Math.min(best, performance.now() - start);
  }

  console.log(`${name}: ${best.toFixed(3)} ms`);
}

/** Fails with the first byte that differs. */
export function expectSame(wanted: Uint8Array, got: Uint8Array, what: () => string): void {
  if (Buffer.compare(wanted, got) !== 0) {
    const at = wanted.findIndex((value, i) => value !== got[i]);
    throw new Error(`byte ${at} is ${got[at]} instead of ${wanted[at]}: ${what()}`);
  }
}
