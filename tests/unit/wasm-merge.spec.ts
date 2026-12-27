// The JIT's modules joined into one (src/player/host/engine/wasm-merge.ts). The modules here are written by the
// WebAssembly specification, as the JIT writes them: all number their types alike and import the same, and each
// exports its one function as "f". The browser's own engine validates and runs what comes out.

import { expect, test } from '@playwright/test';
import { mergeModules } from '../../src/player/host/engine/wasm-merge';

const I32 = 0x7f;

function leb(value: number): number[] {
  return value < 128 ? [value] : [(value & 127) | 128, ...leb(value >>> 7)];
}

const name = (text: string) => [...leb(text.length), ...Buffer.from(text)];
const vector = (items: number[][]) => [...leb(items.length), ...items.flat()];
const section = (id: number, content: number[]) => [id, ...leb(content.length), ...content];

// type 0: (i32) -> i32; type 1: () -> i32, which only some modules have
const TYPE_0 = [0x60, 1, I32, 1, I32];
const TYPE_1 = [0x60, 0, 1, I32];

/** A module that imports the globals env.base and env.factor (the JIT imports no functions) and has one function. */
function module(types: number[][], type: number, body: number[]): Uint8Array {
  const code = [0, ...body, 0x0b];
  return Uint8Array.from([
    ...[0, 0x61, 0x73, 0x6d, 1, 0, 0, 0],
    ...section(1, vector(types)),
    ...section(
      2,
      vector([
        [...name('env'), ...name('base'), 3, I32, 0],
        [...name('env'), ...name('factor'), 3, I32, 0],
      ]),
    ),
    ...section(3, vector([[type]])),
    ...section(7, vector([[...name('f'), 0, 0]])),
    ...section(10, vector([[...leb(code.length), ...code]])),
  ]);
}

/** i32.const, for small numbers that are not negative. */
const number = (value: number) => [
  0x41,
  ...(value < 64 ? [value] : [(value & 127) | 128, ...leb(value >> 7)]),
];

test('each function is there under its number, and runs with the shared imports', () => {
  // f<i>(x) = x * factor + base + i, more than 127 of them: indices and section sizes then take two bytes
  const modules = Array.from({ length: 200 }, (_, i) =>
    module([TYPE_0], 0, [0x20, 0, 0x23, 1, 0x6c, 0x23, 0, 0x6a, ...number(i), 0x6a]),
  );
  // one with a longer list of types, and a function of the other type
  modules.splice(3, 0, module([TYPE_0, TYPE_1], 1, number(4321)));

  const merged = mergeModules(modules);
  expect(WebAssembly.validate(merged)).toBe(true);

  const global = (value: number) => new WebAssembly.Global({ value: 'i32' }, value);
  const env = { base: global(1000), factor: global(2) };
  const { exports } = new WebAssembly.Instance(new WebAssembly.Module(merged), { env });
  const call = (i: number, x: number) => (exports[`f${i}`] as (x: number) => number)(x);

  expect(Object.keys(exports)).toHaveLength(201);
  expect(call(0, 5)).toBe(1010);
  expect(call(3, 0)).toBe(4321);
  expect(call(4, 1)).toBe(1005);
  expect(call(200, 7)).toBe(1213);
});
