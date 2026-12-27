// src/gl on a WebGL context that only notes what it is asked: what the names of shaders and programs stand for, and the
// calls that do not go to WebGL by their names.

import { expect, test } from '@playwright/test';
import { Gles } from '../../src/gl/gles';
import { WasmMemory } from '../../src/player/host/engine/memory';
import type { PlayerExports } from '../../src/player/options';

const CURRENT_PROGRAM = 0x8b8d;

function setUp() {
  const memory = new WasmMemory();
  memory.exports = { memory: { buffer: new ArrayBuffer(4096) } } as unknown as PlayerExports;

  /** The calls, and the objects as they are: deleted, the program in use. */
  const calls: unknown[][] = [];
  const deleted = new Set<object>();
  let current: object | null = null;

  const fake: Record<string, unknown> = {
    CURRENT_PROGRAM,
    createShader: () => ({}),
    createProgram: () => ({}),
    createBuffer: () => ({}),
    deleteShader: (object: object) => deleted.add(object),
    deleteProgram: (object: object) => deleted.add(object),
    useProgram: (program: object | null) => {
      // like WebGL, which refuses a deleted one
      if (!program || !deleted.has(program)) {
        current = program;
      }
    },
    getParameter: (name: number) => (name === CURRENT_PROGRAM ? current : 0),
    getUniformLocation: () => ({}),
    // WebGL has depthRange
    depthRangef: undefined,
  };
  const gl = new Proxy(fake, {
    get: (target, key: string) =>
      typeof target[key] === 'number' || (key in target && !target[key])
        ? target[key]
        : (...args: unknown[]) => {
            calls.push([key, ...args]);
            return (target[key] as ((...a: unknown[]) => unknown) | undefined)?.(...args);
          },
  });

  Object.assign(globalThis, { location: { search: '' } });
  const gles = new Gles(gl as unknown as WebGL2RenderingContext, {} as HTMLCanvasElement, memory, {
    DepthRangef: { ret: 'void', params: [['GLfloat', 'n']] },
  });

  const names = new Map<string, number>();
  /** A `char *` to the text, at its own place. */
  const text = (value: string) => {
    let at = names.get(value);
    if (at === undefined) {
      at = 1024 + names.size * 64;
      memory.writeString(at, 64, value);
      names.set(value, at);
    }

    return at;
  };
  const call = (name: string, ...args: number[]) => {
    memory.uint32s.set(args, 1);
    return gles.call(text(name), 0) | 0;
  };

  /** What WebGL gets for a shader's or a program's name. */
  const object = (name: number, kind: 'Shader' | 'Program' = 'Shader') => {
    calls.length = 0;
    call(`Get${kind}iv`, name, 0, 8);
    return calls[0][1] as object;
  };

  return { call, text, object, calls, memory, isDeleted: (o: object) => deleted.has(o) };
}

test('a deleted shader keeps its name while it is attached', () => {
  const { call, object } = setUp();
  const [program, vertex, fragment] = [call('CreateProgram'), call('CreateShader'), call('CreateShader')];
  const [first, second] = [object(vertex), object(fragment)];
  call('AttachShader', program, vertex);
  call('AttachShader', program, fragment);
  call('DeleteShader', vertex);
  call('DeleteShader', fragment);
  expect(object(vertex)).toBe(first);

  call('DetachShader', program, vertex);
  expect(object(vertex)).not.toBe(first);
  expect(object(fragment)).toBe(second);

  call('DeleteProgram', program);
  expect(object(fragment)).not.toBe(second);
  // names are not used again
  expect(call('CreateShader')).toBe(fragment + 1);
});

test('a deleted program keeps its name and its uniforms while it is in use', () => {
  const { call, text, object, calls, isDeleted } = setUp();
  const [program, other] = [call('CreateProgram'), call('CreateProgram')];
  const first = object(program, 'Program');
  const location = call('GetUniformLocation', program, text('u'));
  call('UseProgram', program);
  call('DeleteProgram', program);
  expect(object(program, 'Program')).toBe(first);

  calls.length = 0;
  call('Uniform1i', location, 1);
  expect(calls[0][1]).not.toBeNull();

  call('UseProgram', other);
  expect(object(program, 'Program')).not.toBe(first);
  // what stands for it is deleted too, so WebGL refuses it as before
  expect(isDeleted(object(program, 'Program'))).toBe(true);
  calls.length = 0;
  call('Uniform1i', location, 1);
  expect(calls[0][1]).toBeNull();
});

test('linking again makes new uniform numbers, and no program has none', () => {
  const { call, text } = setUp();
  const program = call('CreateProgram');
  const location = call('GetUniformLocation', program, text('u'));
  expect(call('GetUniformLocation', program, text('u'))).toBe(location);
  call('LinkProgram', program);
  expect(call('GetUniformLocation', program, text('u'))).toBe(location + 1);
  expect(call('GetUniformLocation', 0, text('u'))).toBe(-1);
});

test('functions that WebGL names otherwise, or lacks', () => {
  const { call, calls, memory } = setUp();
  memory.float32s[1] = 0.25;
  call('ClearDepthf', memory.uint32s[1]);
  expect(calls).toContainEqual(['clearDepth', 0.25]);

  const warnings: string[] = [];
  const { warn } = console;
  console.warn = (line: string) => void warnings.push(line);
  try {
    call('DepthRangef');
    call('DepthRangef');
  } finally {
    console.warn = warn;
  }
  expect(warnings).toEqual([expect.stringContaining('glDepthRangef')]);
});
