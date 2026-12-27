// What the player asks OpenGL about itself.

import type { GLCall, GLCalls, GLContext } from './calls';

/** Extensions of OpenGL ES that WebGL 2 has built in, or that this folder makes up for. */
const ALWAYS_THERE = [
  'GL_OES_packed_depth_stencil',
  'GL_OES_depth24',
  'GL_OES_rgb8_rgba8',
  'GL_EXT_texture_format_BGRA8888',
  'GL_EXT_read_format_bgra',
  'GL_CHROMIUM_map_sub',
  'GL_CHROMIUM_framebuffer_multisample',
  'GL_ANGLE_framebuffer_blit',
  'GL_ANGLE_framebuffer_multisample',
  'GL_EXT_occlusion_query_boolean',
  'GL_CHROMIUM_enable_feature',
  'GL_OES_get_program_binary',
];

/** Those that WebGL has by other names. */
const EXTENSIONS: Record<string, string> = {
  OES_texture_float: 'GL_OES_texture_float',
  OES_texture_half_float: 'GL_OES_texture_half_float',
  OES_texture_float_linear: 'GL_OES_texture_float_linear',
  OES_texture_half_float_linear: 'GL_OES_texture_half_float_linear',
  OES_standard_derivatives: 'GL_OES_standard_derivatives',
  OES_element_index_uint: 'GL_OES_element_index_uint',
  OES_vertex_array_object: 'GL_OES_vertex_array_object',
  EXT_texture_filter_anisotropic: 'GL_EXT_texture_filter_anisotropic',
  ANGLE_instanced_arrays: 'GL_ANGLE_instanced_arrays',
  WEBGL_depth_texture: 'GL_OES_depth_texture GL_ANGLE_depth_texture',
  EXT_frag_depth: 'GL_EXT_frag_depth',
  EXT_blend_minmax: 'GL_EXT_blend_minmax',
  WEBGL_draw_buffers: 'GL_EXT_draw_buffers',
  EXT_shader_texture_lod: 'GL_EXT_shader_texture_lod',
  WEBGL_compressed_texture_s3tc:
    'GL_EXT_texture_compression_dxt1 GL_CHROMIUM_texture_compression_dxt3 GL_CHROMIUM_texture_compression_dxt5',
};

const listExtensions = (gl: WebGL2RenderingContext): string => {
  const names = (gl.getSupportedExtensions() ?? []).map((name) => EXTENSIONS[name]);
  return [...ALWAYS_THERE, ...names.filter(Boolean)].join(' ');
};

/** glGetIntegerv's and glGetFloatv's kinds of answers. */
const toNumbers = (value: unknown): number[] =>
  ArrayBuffer.isView(value) || Array.isArray(value)
    ? Array.from(value as unknown as ArrayLike<number>)
    : [Number(value) || 0];

export function createQueryCalls({ gl, memory, getError }: GLContext, looksForErrors: boolean): GLCalls {
  /** glGetString's answers; the player never frees them. */
  const strings = new Map<number, number>();
  /** glGet...'s names that have been asked for. */
  const asked = new Set<number>();
  /** Stage3D asks at every draw. */
  let maxVertexAttribs = 0;

  // an ES 3.0 device: AIR reads the major version, which Stage3D's standard profiles need
  const describe = (name: number): string => {
    switch (name) {
      case gl.VERSION:
        return 'OpenGL ES 3.0 (WebGL 2.0)';
      case gl.SHADING_LANGUAGE_VERSION:
        return 'OpenGL ES GLSL ES 3.00';
      case 0x1f03: // GL_EXTENSIONS
        return listExtensions(gl);
      default:
        // a text, but the player may ask for a name that has a number
        return String(gl.getParameter(name) || '');
    }
  };

  /**
   * Clears the error that a name unknown to WebGL leaves; only the first time, since asking for it waits for the GPU.
   */
  const thenClearError =
    (query: GLCall): GLCall =>
    (args) => {
      query(args);
      if (!asked.has(args.uint(1))) {
        asked.add(args.uint(1));
        while (getError()) {
          // there can be several
        }
      }
    };

  const getIntegers = thenClearError((args) => {
    const values = toNumbers(gl.getParameter(args.uint(1)));
    memory.int32(args.uint(2), values.length).set(values);
  });

  return {
    /** AIR asks after uploads and changes, only to log the answer: that there is none costs no wait for the GPU. */
    GetError: () => (looksForErrors ? getError() : 0),

    GetString: (args) => {
      const name = args.uint(1);
      let answer = strings.get(name);
      if (!answer) {
        answer = memory.allocateString(describe(name));
        strings.set(name, answer);
      }

      return answer;
    },

    GetIntegerv: (args) => {
      if (args.uint(1) === gl.MAX_VERTEX_ATTRIBS) {
        maxVertexAttribs ||= gl.getParameter(gl.MAX_VERTEX_ATTRIBS);
        memory.int32(args.uint(2))[0] = maxVertexAttribs;
      } else {
        getIntegers(args);
      }
    },
    GetFloatv: thenClearError((args) => {
      const values = toNumbers(gl.getParameter(args.uint(1)));
      memory.float32(args.uint(2), values.length).set(values);
    }),
    GetBooleanv: thenClearError((args) => {
      memory.bytes[args.uint(2)] = gl.getParameter(args.uint(1)) ? 1 : 0;
    }),
    GetBufferParameteriv: (args) => {
      memory.int32(args.uint(3))[0] = Number(gl.getBufferParameter(args.uint(1), args.uint(2)));
    },
  };
}
