// Shaders, programs and uniforms.

import type { CallArguments, GLCalls, GLContext } from './calls';

export function createProgramCalls({ gl, memory, objects }: GLContext): GLCalls {
  /** WebGL's uniform locations by the numbers OpenGL knows them by. */
  const locations: (WebGLUniformLocation | null)[] = [null];
  /** The numbers by the uniforms' names, for each program: asking WebGL takes long. */
  const uniforms = new WeakMap<WebGLProgram, Map<string, number>>();

  const getShader = (args: CallArguments) => objects.get<WebGLShader>(args.uint(1))!;
  const getProgram = (args: CallArguments) => objects.get<WebGLProgram>(args.uint(1))!;
  const getLocation = (args: CallArguments) => locations[args.int(1)] ?? null;

  /** A `char *` and the length it has room for, and where its real length goes. */
  const answerText = (text: string | null, at: number, size: number, lengthAt: number) => {
    memory.writeString(at, Math.max(1, size), text ?? '');
    if (lengthAt) {
      memory.int32(lengthAt)[0] = memory.bytes.indexOf(0, at) - at;
    }
  };

  const answerNumber = (at: number, value: number | boolean | null) => {
    memory.int32(at)[0] = Number(value);
  };

  const findUniform = (program: WebGLProgram, name: string): number => {
    const location = gl.getUniformLocation(program, name);
    return location ? locations.push(location) - 1 : -1;
  };

  const createUniformCalls = (): GLCalls => ({
    Uniform1f: (args) => gl.uniform1f(getLocation(args), args.float(2)),
    Uniform2f: (args) => gl.uniform2f(getLocation(args), args.float(2), args.float(3)),
    Uniform3f: (args) => gl.uniform3f(getLocation(args), args.float(2), args.float(3), args.float(4)),
    Uniform4f: (args) =>
      gl.uniform4f(getLocation(args), args.float(2), args.float(3), args.float(4), args.float(5)),
    Uniform1i: (args) => gl.uniform1i(getLocation(args), args.int(2)),
    Uniform2i: (args) => gl.uniform2i(getLocation(args), args.int(2), args.int(3)),
    Uniform3i: (args) => gl.uniform3i(getLocation(args), args.int(2), args.int(3), args.int(4)),
    Uniform4i: (args) => gl.uniform4i(getLocation(args), args.int(2), args.int(3), args.int(4), args.int(5)),

    // location, count, values
    Uniform1fv: (args) => gl.uniform1fv(getLocation(args), memory.float32(args.uint(3), args.uint(2))),
    Uniform2fv: (args) => gl.uniform2fv(getLocation(args), memory.float32(args.uint(3), args.uint(2) * 2)),
    Uniform3fv: (args) => gl.uniform3fv(getLocation(args), memory.float32(args.uint(3), args.uint(2) * 3)),
    Uniform4fv: (args) => gl.uniform4fv(getLocation(args), memory.float32(args.uint(3), args.uint(2) * 4)),
    Uniform1iv: (args) => gl.uniform1iv(getLocation(args), memory.int32(args.uint(3), args.uint(2))),
    Uniform2iv: (args) => gl.uniform2iv(getLocation(args), memory.int32(args.uint(3), args.uint(2) * 2)),
    Uniform3iv: (args) => gl.uniform3iv(getLocation(args), memory.int32(args.uint(3), args.uint(2) * 3)),
    Uniform4iv: (args) => gl.uniform4iv(getLocation(args), memory.int32(args.uint(3), args.uint(2) * 4)),

    // location, count, transpose, values
    UniformMatrix2fv: (args) =>
      gl.uniformMatrix2fv(getLocation(args), args.boolean(3), memory.float32(args.uint(4), args.uint(2) * 4)),
    UniformMatrix3fv: (args) =>
      gl.uniformMatrix3fv(getLocation(args), args.boolean(3), memory.float32(args.uint(4), args.uint(2) * 9)),
    UniformMatrix4fv: (args) =>
      gl.uniformMatrix4fv(
        getLocation(args),
        args.boolean(3),
        memory.float32(args.uint(4), args.uint(2) * 16),
      ),
  });

  return {
    ...createUniformCalls(),

    CreateShader: (args) => objects.add(gl.createShader(args.uint(1))),
    DeleteShader: (args) => gl.deleteShader(getShader(args)),
    ShaderSource: (args) => {
      const count = args.uint(2);
      const strings = memory.uint32(args.uint(3), count);
      const lengths = args.uint(4) ? memory.int32(args.uint(4), count) : null;

      let source = '';
      strings.forEach((at, i) => {
        const length = lengths?.[i] ?? -1;
        source += length >= 0 ? memory.text(at, length) : memory.string(at);
      });
      gl.shaderSource(getShader(args), source);
    },
    GetShaderiv: (args) => answerNumber(args.uint(3), gl.getShaderParameter(getShader(args), args.uint(2))),
    GetShaderInfoLog: (args) =>
      answerText(gl.getShaderInfoLog(getShader(args)), args.uint(4), args.int(2), args.uint(3)),
    GetAttachedShaders: () => 0,
    GetShaderPrecisionFormat: (args) => {
      const format = gl.getShaderPrecisionFormat(args.uint(1), args.uint(2));
      memory.int32(args.uint(3), 2).set([format?.rangeMin ?? 0, format?.rangeMax ?? 0]);
      answerNumber(args.uint(4), format?.precision ?? 0);
    },

    CreateProgram: () => objects.add(gl.createProgram()),
    DeleteProgram: (args) => {
      const program = getProgram(args);
      if (program) {
        uniforms.delete(program);
        gl.deleteProgram(program);
      }
    },
    LinkProgram: (args) => {
      const program = getProgram(args);
      uniforms.delete(program);
      gl.linkProgram(program);
    },
    GetProgramiv: (args) =>
      answerNumber(args.uint(3), gl.getProgramParameter(getProgram(args), args.uint(2))),
    GetProgramInfoLog: (args) =>
      answerText(gl.getProgramInfoLog(getProgram(args)), args.uint(4), args.int(2), args.uint(3)),

    GetAttribLocation: (args) => gl.getAttribLocation(getProgram(args), memory.string(args.uint(2))),
    BindAttribLocation: (args) =>
      gl.bindAttribLocation(getProgram(args), args.uint(2), memory.string(args.uint(3))),
    GetActiveAttrib: (args) => {
      const info = gl.getActiveAttrib(getProgram(args), args.uint(2));
      if (info) {
        answerText(info.name, args.uint(7), args.int(3), args.uint(4));
        answerNumber(args.uint(5), info.size);
        answerNumber(args.uint(6), info.type);
      }
    },
    GetActiveUniform: (args) => {
      const info = gl.getActiveUniform(getProgram(args), args.uint(2));
      if (info) {
        answerText(info.name, args.uint(7), args.int(3), args.uint(4));
        answerNumber(args.uint(5), info.size);
        answerNumber(args.uint(6), info.type);
      }
    },
    GetUniformLocation: (args) => {
      const program = getProgram(args);
      const name = memory.string(args.uint(2));

      let known = uniforms.get(program);
      if (!known) {
        known = new Map();
        uniforms.set(program, known);
      }

      let number = known.get(name);
      if (number === undefined) {
        number = findUniform(program, name);
        known.set(name, number);
      }

      return number;
    },
  };
}
