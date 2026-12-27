// What the groups of OpenGL ES functions in this folder share.

import type { WasmMemory } from '../player/host/engine/memory';

/** The arguments of a call: 32 bits each, from number 1 on, as OpenGL's manual has them. */
export class CallArguments {
  private start = 0;

  constructor(private readonly memory: WasmMemory) {}

  /** Points it at the next call's; there is one object for all calls. */
  at(address: number): this {
    this.start = address >> 2;
    return this;
  }

  uint(n: number): number {
    return this.memory.uint32s[this.start + n];
  }

  int(n: number): number {
    return this.uint(n) | 0;
  }

  float(n: number): number {
    return this.memory.float32s[this.start + n];
  }

  boolean(n: number): boolean {
    return !!(this.uint(n) & 0xff);
  }
}

/** One function; what it returns goes to C, nothing as 0. */
export type GLCall = (args: CallArguments) => number | void;
export type GLCalls = Record<string, GLCall>;

/** WebGL's objects by the names (numbers) that OpenGL knows them by. */
export class GLObjects {
  private readonly objects: (object | null)[] = [null];

  get<T extends object>(name: number): T | null {
    return (this.objects[name] as T | null | undefined) ?? null;
  }

  add(object: object | null): number {
    return this.objects.push(object) - 1;
  }

  /** `standIn`: what the name stands for from now on. */
  remove(name: number, standIn: object | null = null): void {
    this.objects[name] = standIn;
  }

  /** 0 when it has none. */
  nameOf(object: object): number {
    return Math.max(0, this.objects.indexOf(object));
  }
}

export interface GLStats {
  calls: number;
  draws: number;
  presents: number;
  /** Real calls of glGetError: each waits for the GPU. */
  getErrors: number;
  /** What glGetError said after the last picture, when errors are looked for. */
  presentError?: number;
  /** Sound frames written (host/media/audio.ts). */
  audioFrames?: number;
  /** The names and arguments of the calls, when it is there. */
  log?: string[];
  /** The framebuffer that stands for the screen. */
  fb: () => WebGLFramebuffer | null;
}

export interface GLContext {
  readonly gl: WebGL2RenderingContext;
  readonly memory: WasmMemory;
  readonly objects: GLObjects;
  readonly stats: GLStats;
  getError(): number;
}

/** The glGen... and glDelete... of one kind of objects. */
export function createNameCalls<T extends object>(
  { memory, objects }: GLContext,
  kind: string,
  create: () => T,
  remove: (object: T, name: number) => void,
): GLCalls {
  return {
    ['Gen' + kind]: (args) => {
      const names = memory.uint32(args.uint(2), args.uint(1));
      for (let i = 0; i < names.length; i++) {
        names[i] = objects.add(create());
      }
    },

    ['Delete' + kind]: (args) => {
      for (const name of memory.uint32(args.uint(2), args.uint(1))) {
        const object = objects.get<T>(name);
        if (object) {
          remove(object, name);
          objects.remove(name);
        }
      }
    },
  };
}
