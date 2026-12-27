// OpenGL ES for the player, on a WebGL 2 context. The player calls every function through host_gl, with its name and
// the address of its arguments (native/build/gl_entry_points.py makes that side).
//
// Functions that pass memory, or that differ between the two, are in the other files of this folder; the rest have the
// same parameters in WebGL and are called by their signatures.

import type { WasmMemory } from '../player/host/engine/memory';
import { CallArguments, type GLCall, type GLCalls, type GLContext, GLObjects, type GLStats } from './calls';
import { createDrawingCalls } from './drawing';
import { createFramebuffers } from './framebuffers';
import { createProgramCalls } from './programs';
import { createQueryCalls } from './queries';
import type { GLParameter, GLSignatures } from './signatures';
import { createTextureCalls } from './textures';

const MAX_LOG = 5000;

/** Parameters with these names are objects, which WebGL has instead of numbers. */
const OBJECTS = new Set(['program', 'shader', 'buffer', 'texture', 'framebuffer', 'renderbuffer']);

const isFloat = (type: string) => type === 'GLfloat' || type === 'GLclampf';

export class Gles {
  readonly stats: GLStats;
  private readonly args: CallArguments;
  private readonly objects = new GLObjects();
  private readonly framebuffers: ReturnType<typeof createFramebuffers>;
  private readonly calls: GLCalls;
  /** By the address of the name. */
  private readonly callsByAddress = new Map<number, { name: string; call: GLCall }>();
  /** The page has ?glerrors. */
  private readonly looksForErrors = /[?&]glerrors\b/.test(location.search);

  constructor(
    private readonly gl: WebGL2RenderingContext,
    canvas: HTMLCanvasElement,
    private readonly memory: WasmMemory,
    private readonly signatures: GLSignatures,
  ) {
    this.args = new CallArguments(memory);
    this.stats = {
      calls: 0,
      draws: 0,
      presents: 0,
      getErrors: 0,
      fb: () => this.framebuffers.getScreen(),
    };

    const context: GLContext = {
      gl,
      memory,
      objects: this.objects,
      stats: this.stats,
      getError: () => this.getError(),
    };

    this.framebuffers = createFramebuffers(context, canvas);
    this.calls = {
      ...createQueryCalls(context, this.looksForErrors),
      ...createProgramCalls(context),
      ...createTextureCalls(context),
      ...createDrawingCalls(context),
      ...this.framebuffers.calls,
    };
  }

  /** host_gl: the addresses of the function's name and of its arguments. Returns 32 bits. */
  call(name: number, args: number): number {
    let entry = this.callsByAddress.get(name);
    if (!entry) {
      const text = this.memory.string(name);
      entry = { name: text, call: this.calls[text] ?? this.createPlainCall(text) };
      this.callsByAddress.set(name, entry);
    }

    this.stats.calls++;
    this.args.at(args);
    if (this.stats.log) {
      this.logCall(entry.name);
    }

    return Number(entry.call(this.args) ?? 0) >>> 0;
  }

  /** The size of the layer that the bound renderbuffer is for. */
  drawable(width: number, height: number): void {
    this.log(`EAGL.renderbufferStorage(${width},${height})`);
    this.framebuffers.setDrawable(width, height);
  }

  /** Shows the picture. */
  present(): void {
    this.log('EAGL.present');
    this.stats.presents++;
    this.framebuffers.present();
    if (this.looksForErrors) {
      this.stats.presentError = this.getError();
    }
  }

  private getError(): number {
    this.stats.getErrors++;
    return this.gl.getError();
  }

  /** A function whose WebGL counterpart takes the same arguments. */
  private createPlainCall(name: string): GLCall {
    const method = name[0].toLowerCase() + name.slice(1);
    const signature = this.signatures[name];
    const call = (this.gl as unknown as Record<string, undefined | ((...args: unknown[]) => unknown)>)[
      method
    ];

    if (!signature || !call) {
      // once: call() keeps what this returns
      console.warn(`[reflashed] the OpenGL ES function gl${name} is missing: its calls do nothing`);
      return () => 0;
    }

    if (signature.params.some(([type]) => type.includes('*'))) {
      throw new Error('unhandled pointer arg in ' + name);
    }

    const readers = signature.params.map((parameter, i) => this.createReader(parameter, i + 1));
    return (args) => {
      const result = call.apply(
        this.gl,
        readers.map((read) => read(args)),
      );
      return typeof result === 'number' || typeof result === 'boolean' ? Number(result) : 0;
    };
  }

  private createReader([type, name]: GLParameter, n: number): (args: CallArguments) => unknown {
    if (isFloat(type)) {
      return (args) => args.float(n);
    }

    if (type === 'GLboolean') {
      return (args) => args.boolean(n);
    }

    if (type === 'GLuint' && OBJECTS.has(name)) {
      return (args) => this.objects.get(args.uint(n));
    }

    return type === 'GLint' || type === 'GLsizei' ? (args) => args.int(n) : (args) => args.uint(n);
  }

  private log(line: string): void {
    if (this.stats.log && this.stats.log.length < MAX_LOG) {
      this.stats.log.push(line);
    }
  }

  private logCall(name: string): void {
    const values = (this.signatures[name]?.params ?? []).map(([type], i) =>
      isFloat(type) ? Number(this.args.float(i + 1).toFixed(3)) : this.args.uint(i + 1),
    );
    this.log(`${name}(${values.join(',')})`);
  }
}
