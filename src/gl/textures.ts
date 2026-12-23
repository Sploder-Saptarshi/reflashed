// Textures, and reading pixels.

import { createNameCalls, type CallArguments, type GLCalls, type GLContext } from './calls';

/** Of WebGL's rows, unless glPixelStorei says otherwise: the player does not. */
const ROW_ALIGNMENT = 4;
/** GL_EXT_read_format_bgra, for BitmapData from Context3D. */
const BGRA = 0x80e1;
const HALF_FLOAT_OES = 0x8d61;

/** The textures bound to a texture unit. */
interface Unit {
  flat: WebGLTexture | null;
  cube: WebGLTexture | null;
}

export function createTextureCalls(context: GLContext): GLCalls {
  const { gl, memory, objects } = context;
  const { TEXTURE0, TEXTURE_2D, TEXTURE_CUBE_MAP } = gl;

  // kept here because asking WebGL waits for the GPU
  const units: Unit[] = [{ flat: null, cube: null }];
  let unit = units[0];

  const bytesPerPixel = (format: number, type: number): number => {
    const channels = { [gl.ALPHA]: 1, [gl.RGB]: 3, [gl.LUMINANCE]: 1, [gl.LUMINANCE_ALPHA]: 2 }[format] ?? 4;

    switch (type) {
      case gl.UNSIGNED_SHORT_4_4_4_4:
      case gl.UNSIGNED_SHORT_5_5_5_1:
      case gl.UNSIGNED_SHORT_5_6_5:
        return 2;
      case gl.FLOAT:
        return 4 * channels;
      case HALF_FLOAT_OES:
        return 2 * channels;
      default:
        return channels;
    }
  };

  const pixels = (at: number, format: number, type: number, width: number, height: number) => {
    const stride = Math.ceil((width * bytesPerPixel(format, type)) / ROW_ALIGNMENT) * ROW_ALIGNMENT;
    return memory.bytes.subarray(at, at + stride * height);
  };

  /**
   * WebGL has no texture of the name 0, but Flash sets parameters while that is bound; and it has only the filters and
   * the wrapping (0x2800 to 0x2803).
   */
  const canSetParameter = (args: CallArguments): boolean => {
    const isKnown = args.uint(2) >= gl.TEXTURE_MAG_FILTER && args.uint(2) <= gl.TEXTURE_WRAP_T;
    return isKnown && !!(args.uint(1) === TEXTURE_CUBE_MAP ? unit.cube : unit.flat);
  };

  return {
    ...createNameCalls(
      context,
      'Textures',
      () => gl.createTexture(),
      (texture) => {
        for (const bound of units) {
          if (bound?.flat === texture) {
            bound.flat = null;
          }

          if (bound?.cube === texture) {
            bound.cube = null;
          }
        }

        gl.deleteTexture(texture);
      },
    ),

    ActiveTexture: (args) => {
      const index = args.uint(1) - TEXTURE0;
      units[index] ??= { flat: null, cube: null };
      unit = units[index];
      gl.activeTexture(args.uint(1));
    },
    BindTexture: (args) => {
      const target = args.uint(1);
      const texture = objects.get<WebGLTexture>(args.uint(2));

      if (target === TEXTURE_2D) {
        unit.flat = texture;
      } else if (target === TEXTURE_CUBE_MAP) {
        unit.cube = texture;
      }

      gl.bindTexture(target, texture);
    },
    TexParameteri: (args) => {
      if (canSetParameter(args)) {
        gl.texParameteri(args.uint(1), args.uint(2), args.int(3));
      }
    },
    TexParameterf: (args) => {
      if (canSetParameter(args)) {
        gl.texParameterf(args.uint(1), args.uint(2), args.float(3));
      }
    },
    GetTexParameteriv: (args) => {
      memory.int32(args.uint(3))[0] = Number(gl.getTexParameter(args.uint(1), args.uint(2)));
    },

    // target, level, internal format, width, height, border, format, type, pixels
    TexImage2D: (args) => {
      const width = args.int(4);
      const height = args.int(5);
      const format = args.uint(7);
      const type = args.uint(8);
      const at = args.uint(9);

      gl.texImage2D(
        args.uint(1),
        args.int(2),
        args.int(3),
        width,
        height,
        args.int(6),
        format,
        type,
        at ? pixels(at, format, type, width, height) : null,
      );
    },
    // target, level, x, y, width, height, format, type, pixels
    TexSubImage2D: (args) => {
      const width = args.int(5);
      const height = args.int(6);
      const format = args.uint(7);
      const type = args.uint(8);

      gl.texSubImage2D(
        args.uint(1),
        args.int(2),
        args.int(3),
        args.int(4),
        width,
        height,
        format,
        type,
        pixels(args.uint(9), format, type, width, height),
      );
    },
    // target, level, internal format, width, height, border, size, data
    CompressedTexImage2D: (args) =>
      gl.compressedTexImage2D(
        args.uint(1),
        args.int(2),
        args.uint(3),
        args.int(4),
        args.int(5),
        args.int(6),
        memory.bytes.subarray(args.uint(8), args.uint(8) + args.uint(7)),
      ),

    // x, y, width, height, format, type, pixels
    ReadPixels: (args) => {
      const [x, y, width, height] = [args.int(1), args.int(2), args.int(3), args.int(4)];
      const format = args.uint(5);
      const type = args.uint(6);
      const target = pixels(args.uint(7), format, type, width, height);

      if (format !== BGRA) {
        gl.readPixels(x, y, width, height, format, type, target);
        return;
      }

      // WebGL reads RGBA only
      gl.readPixels(x, y, width, height, gl.RGBA, gl.UNSIGNED_BYTE, target);
      for (let i = 0; i < target.length; i += 4) {
        const red = target[i];
        target[i] = target[i + 2];
        target[i + 2] = red;
      }
    },
  };
}
