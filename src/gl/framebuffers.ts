// Framebuffers and renderbuffers, with iOS's ways: the multisample extension of ES 2, and EAGL's drawable, which is a
// renderbuffer that goes to the screen, here the canvas. iOS has no framebuffer for the window: AIR binds 0 for "the
// screen", which is the framebuffer with the drawable.

import { createNameCalls, type GLCalls, type GLContext } from './calls';

type Size = [width: number, height: number];

/** glDiscardFramebufferEXT's names of what a framebuffer has. */
const COLOR_EXT = 0x1800;
const DEPTH_EXT = 0x1801;
const STENCIL_EXT = 0x1802;

export function createFramebuffers(context: GLContext, canvas: HTMLCanvasElement) {
  const { gl, memory, objects } = context;
  const { COLOR_ATTACHMENT0, RENDERBUFFER, READ_FRAMEBUFFER, DRAW_FRAMEBUFFER } = gl;

  let drawable: WebGLRenderbuffer | null = null;
  let drawableSize: Size = [0, 0];
  /** The framebuffer with the drawable. */
  let screen: WebGLFramebuffer | null = null;

  // noted as they are set, because asking WebGL waits for the GPU
  const sizes = new WeakMap<WebGLRenderbuffer, Size>();
  const colorAttachments = new WeakMap<WebGLFramebuffer, WebGLRenderbuffer>();

  const boundFramebuffer = (target: number) =>
    gl.getParameter(
      target === READ_FRAMEBUFFER ? gl.READ_FRAMEBUFFER_BINDING : gl.FRAMEBUFFER_BINDING,
    ) as WebGLFramebuffer | null;

  const boundRenderbuffer = () => gl.getParameter(gl.RENDERBUFFER_BINDING) as WebGLRenderbuffer | null;

  const noteSize = (size: Size) => {
    const renderbuffer = boundRenderbuffer();
    if (renderbuffer) {
      sizes.set(renderbuffer, size);
    }
  };

  const noteAttachment = (target: number, attachment: number, renderbuffer: WebGLRenderbuffer | null) => {
    const framebuffer = attachment === COLOR_ATTACHMENT0 && boundFramebuffer(target);
    if (!framebuffer) {
      return;
    }

    if (renderbuffer) {
      colorAttachments.set(framebuffer, renderbuffer);
    } else {
      colorAttachments.delete(framebuffer);
    }
  };

  /** Of the framebuffer to read from. */
  const getReadSize = (): Size => {
    const framebuffer = boundFramebuffer(READ_FRAMEBUFFER);
    const renderbuffer = framebuffer && colorAttachments.get(framebuffer);
    return (renderbuffer && sizes.get(renderbuffer)) || drawableSize;
  };

  /** Copies the whole picture between the bound framebuffers. */
  const copyColors = ([width, height]: Size) => {
    const isClipped = gl.isEnabled(gl.SCISSOR_TEST);
    if (isClipped) {
      gl.disable(gl.SCISSOR_TEST);
    }

    gl.blitFramebuffer(0, 0, width, height, 0, 0, width, height, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    if (isClipped) {
      gl.enable(gl.SCISSOR_TEST);
    }
  };

  const attachmentOf = (name: number): number =>
    ({
      [COLOR_EXT]: COLOR_ATTACHMENT0,
      [DEPTH_EXT]: gl.DEPTH_ATTACHMENT,
      [STENCIL_EXT]: gl.STENCIL_ATTACHMENT,
    })[name] ?? name;

  const invalidate = (target: number, count: number, at: number) =>
    gl.invalidateFramebuffer(target, Array.from(memory.uint32(at, count)).map(attachmentOf));

  const calls: GLCalls = {
    ...createNameCalls(
      context,
      'Framebuffers',
      () => gl.createFramebuffer(),
      (framebuffer) => gl.deleteFramebuffer(framebuffer),
    ),
    ...createNameCalls(
      context,
      'Renderbuffers',
      () => gl.createRenderbuffer(),
      (renderbuffer) => gl.deleteRenderbuffer(renderbuffer),
    ),

    BindFramebuffer: (args) =>
      gl.bindFramebuffer(args.uint(1), args.uint(2) ? objects.get(args.uint(2)) : screen),
    // target, attachment, kind, renderbuffer
    FramebufferRenderbuffer: (args) => {
      const [target, attachment] = [args.uint(1), args.uint(2)];
      const renderbuffer = objects.get<WebGLRenderbuffer>(args.uint(4));

      gl.framebufferRenderbuffer(target, attachment, args.uint(3), renderbuffer);
      noteAttachment(target, attachment, renderbuffer);
      if (renderbuffer && renderbuffer === drawable && attachment === COLOR_ATTACHMENT0) {
        screen = boundFramebuffer(DRAW_FRAMEBUFFER);
      }
    },
    // target, attachment, kind, texture, level
    FramebufferTexture2D: (args) => {
      const [target, attachment] = [args.uint(1), args.uint(2)];
      noteAttachment(target, attachment, null);
      gl.framebufferTexture2D(target, attachment, args.uint(3), objects.get(args.uint(4)), args.int(5));
    },
    GetFramebufferAttachmentParameteriv: (args) => {
      const value: unknown = gl.getFramebufferAttachmentParameter(args.uint(1), args.uint(2), args.uint(3));
      const isObject = typeof value === 'object' && value !== null;
      memory.int32(args.uint(4))[0] = isObject ? objects.nameOf(value) : Number(value);
    },

    // target, format, width, height
    RenderbufferStorage: (args) => {
      noteSize([args.uint(3), args.uint(4)]);
      gl.renderbufferStorage(args.uint(1), args.uint(2), args.int(3), args.int(4));
    },
    GetRenderbufferParameteriv: (args) => {
      memory.int32(args.uint(3))[0] = Number(gl.getRenderbufferParameter(args.uint(1), args.uint(2)));
    },

    // target, count, attachments
    DrawBuffers: (args) => gl.drawBuffers(Array.from(memory.uint32(args.uint(2), args.uint(1)))),
    InvalidateFramebuffer: (args) => invalidate(args.uint(1), args.uint(2), args.uint(3)),
    DiscardFramebufferEXT: (args) => invalidate(args.uint(1), args.uint(2), args.uint(3)),

    ResolveMultisampleFramebufferAPPLE: () => copyColors(getReadSize()),
  };

  // target, samples, format, width, height
  calls.RenderbufferStorageMultisample = calls.RenderbufferStorageMultisampleAPPLE = (args) => {
    const samples = Math.min(args.uint(2), (gl.getParameter(gl.MAX_SAMPLES) as number) || 0);
    noteSize([args.uint(4), args.uint(5)]);
    gl.renderbufferStorageMultisample(args.uint(1), samples, args.uint(3), args.int(4), args.int(5));
  };

  return {
    calls,

    getScreen: () => screen,

    /**
     * -[EAGLContext renderbufferStorage:fromDrawable:]: the bound renderbuffer becomes the drawable. 0 x 0 (no layer)
     * only lets its memory go: the screen keeps the last picture, as on iOS.
     */
    setDrawable: (width: number, height: number) => {
      drawable = boundRenderbuffer();
      drawableSize = [width, height];
      if (width > 0 && height > 0 && (canvas.width !== width || canvas.height !== height)) {
        canvas.width = width;
        canvas.height = height;
      }

      noteSize(drawableSize);
      gl.renderbufferStorage(RENDERBUFFER, gl.RGBA8, width, height);
    },

    /** -[EAGLContext presentRenderbuffer:]: copies the drawable to the canvas. */
    present: () => {
      if (!screen) {
        return;
      }

      const source = boundFramebuffer(READ_FRAMEBUFFER);
      const target = boundFramebuffer(DRAW_FRAMEBUFFER);

      gl.bindFramebuffer(READ_FRAMEBUFFER, screen);
      gl.bindFramebuffer(DRAW_FRAMEBUFFER, null);
      copyColors(drawableSize);
      gl.bindFramebuffer(READ_FRAMEBUFFER, source);
      gl.bindFramebuffer(DRAW_FRAMEBUFFER, target);
    },
  };
}
