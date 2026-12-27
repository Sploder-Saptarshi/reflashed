// Buffers, vertex attributes and drawing.
//
// OpenGL ES 2 lets vertex attributes and indices point at ordinary memory; WebGL does not. Such attributes are kept
// here and copied into buffers at each draw. How much to copy depends on the highest index a draw uses, so element
// buffers have a second copy here.

import { createNameCalls, type GLCall, type CallArguments, type GLCalls, type GLContext } from './calls';

interface Attribute {
  /** Numbers per vertex. */
  size: number;
  type: number;
  isNormalized: boolean;
  stride: number;
  /** An address, or an offset in the buffer. */
  pointer: number;
  isInMemory: boolean;
}

export function createDrawingCalls(context: GLContext): GLCalls {
  const { gl, memory, objects, stats } = context;
  const { ARRAY_BUFFER, ELEMENT_ARRAY_BUFFER, STREAM_DRAW, UNSIGNED_SHORT, UNSIGNED_INT } = gl;

  const bytesPerElement: Record<number, number> = {
    [gl.BYTE]: 1,
    [gl.UNSIGNED_BYTE]: 1,
    [gl.SHORT]: 2,
    [gl.UNSIGNED_SHORT]: 2,
    [gl.HALF_FLOAT]: 2,
    // GL_HALF_FLOAT_OES
    0x8d61: 2,
  };
  const sizeOf = (type: number) => bytesPerElement[type] ?? 4;

  /** Names of the bound buffers. */
  let arrayBuffer = 0;
  let elementBuffer = 0;
  /** What the element buffers hold, by name. */
  const elements = new Map<number, Uint8Array>();

  const attributes: Attribute[] = [];
  const enabled = new Set<number>();
  /** Buffers for attributes in memory, by the attribute's index. */
  const attributeBuffers: WebGLBuffer[] = [];
  let indexBuffer: WebGLBuffer | null = null;

  const hasAttributesInMemory = () => {
    for (const index of enabled) {
      if (attributes[index]?.isInMemory) {
        return true;
      }
    }

    return false;
  };

  /** Copies the vertices up to `lastVertex`. */
  const uploadAttributes = (lastVertex: number) => {
    for (const index of enabled) {
      const attribute = attributes[index];
      if (!attribute?.isInMemory) {
        continue;
      }

      const { size, type, isNormalized, pointer } = attribute;
      const vertexSize = size * sizeOf(type);
      const stride = attribute.stride || vertexSize;
      const length = lastVertex * stride + vertexSize;

      attributeBuffers[index] ??= gl.createBuffer();
      gl.bindBuffer(ARRAY_BUFFER, attributeBuffers[index]);
      gl.bufferData(ARRAY_BUFFER, memory.bytes.subarray(pointer, pointer + length), STREAM_DRAW);
      gl.vertexAttribPointer(index, size, type, isNormalized, stride, 0);
    }

    gl.bindBuffer(ARRAY_BUFFER, objects.get(arrayBuffer));
  };

  const highestIndex = (indices: Uint8Array, type: number): number => {
    // a copy, which is aligned
    const { buffer } = indices.slice();
    const numbers =
      type === UNSIGNED_INT
        ? new Uint32Array(buffer)
        : type === UNSIGNED_SHORT
          ? new Uint16Array(buffer)
          : new Uint8Array(buffer);

    let highest = 0;
    for (const index of numbers) {
      highest = Math.max(highest, index);
    }

    return highest;
  };

  const drawElements = (args: CallArguments, instances?: number) => {
    const mode = args.uint(1);
    const count = args.int(2);
    const type = args.uint(3);
    const pointer = args.uint(4);
    const areIndicesInMemory = !elementBuffer;

    if (areIndicesInMemory || hasAttributesInMemory()) {
      const source = areIndicesInMemory ? memory.bytes : elements.get(elementBuffer);
      const indices = source?.subarray(pointer, pointer + count * sizeOf(type)) ?? new Uint8Array(0);

      if (hasAttributesInMemory()) {
        uploadAttributes(highestIndex(indices, type));
      }

      if (areIndicesInMemory) {
        indexBuffer ??= gl.createBuffer();
        gl.bindBuffer(ELEMENT_ARRAY_BUFFER, indexBuffer);
        gl.bufferData(ELEMENT_ARRAY_BUFFER, indices, STREAM_DRAW);
      }
    }

    const offset = areIndicesInMemory ? 0 : pointer;
    stats.draws++;
    if (instances === undefined) {
      gl.drawElements(mode, count, type, offset);
    } else {
      gl.drawElementsInstanced(mode, count, type, offset, instances);
    }

    if (areIndicesInMemory) {
      gl.bindBuffer(ELEMENT_ARRAY_BUFFER, null);
    }
  };

  const drawArrays =
    (draw: GLCall): GLCall =>
    (args) => {
      if (hasAttributesInMemory()) {
        uploadAttributes(args.int(2) + args.int(3) - 1);
      }

      stats.draws++;
      draw(args);
    };

  return {
    ...createNameCalls(
      context,
      'Buffers',
      () => gl.createBuffer(),
      (buffer, name) => {
        elements.delete(name);
        arrayBuffer = arrayBuffer === name ? 0 : arrayBuffer;
        elementBuffer = elementBuffer === name ? 0 : elementBuffer;
        gl.deleteBuffer(buffer);
      },
    ),

    BindBuffer: (args) => {
      const target = args.uint(1);
      const name = args.uint(2);

      if (target === ARRAY_BUFFER) {
        arrayBuffer = name;
      } else if (target === ELEMENT_ARRAY_BUFFER) {
        elementBuffer = name;
      }

      gl.bindBuffer(target, objects.get(name));
    },
    BufferData: (args) => {
      const target = args.uint(1);
      const size = args.uint(2);
      const pointer = args.uint(3);
      const usage = args.uint(4);
      const data = pointer ? memory.bytes.subarray(pointer, pointer + size) : null;

      if (target === ELEMENT_ARRAY_BUFFER && elementBuffer) {
        elements.set(elementBuffer, data?.slice() ?? new Uint8Array(size));
      }

      if (data) {
        gl.bufferData(target, data, usage);
      } else {
        gl.bufferData(target, size, usage);
      }
    },
    BufferSubData: (args) => {
      const target = args.uint(1);
      const offset = args.uint(2);
      const size = args.uint(3);
      const pointer = args.uint(4);
      const data = memory.bytes.subarray(pointer, pointer + size);

      if (target === ELEMENT_ARRAY_BUFFER) {
        const copy = elements.get(elementBuffer);
        copy?.set(data.subarray(0, Math.max(0, copy.length - offset)), Math.min(offset, copy.length));
      }

      gl.bufferSubData(target, offset, data);
    },

    VertexAttribPointer: (args) => {
      const index = args.uint(1);
      const attribute: Attribute = {
        size: args.uint(2),
        type: args.uint(3),
        isNormalized: args.boolean(4),
        stride: args.int(5),
        pointer: args.uint(6),
        isInMemory: !arrayBuffer,
      };

      attributes[index] = attribute;
      if (!attribute.isInMemory) {
        const { size, type, isNormalized, stride, pointer } = attribute;
        gl.vertexAttribPointer(index, size, type, isNormalized, stride, pointer);
      }
    },
    EnableVertexAttribArray: (args) => {
      enabled.add(args.uint(1));
      gl.enableVertexAttribArray(args.uint(1));
    },
    DisableVertexAttribArray: (args) => {
      enabled.delete(args.uint(1));
      gl.disableVertexAttribArray(args.uint(1));
    },
    VertexAttrib1fv: (args) => gl.vertexAttrib1fv(args.uint(1), memory.float32(args.uint(2), 1)),
    VertexAttrib2fv: (args) => gl.vertexAttrib2fv(args.uint(1), memory.float32(args.uint(2), 2)),
    VertexAttrib3fv: (args) => gl.vertexAttrib3fv(args.uint(1), memory.float32(args.uint(2), 3)),
    VertexAttrib4fv: (args) => gl.vertexAttrib4fv(args.uint(1), memory.float32(args.uint(2), 4)),

    // WebGL has it by another name
    ClearDepthf: (args) => gl.clearDepth(args.float(1)),

    DrawArrays: drawArrays((args) => gl.drawArrays(args.uint(1), args.int(2), args.int(3))),
    DrawArraysInstanced: drawArrays((args) =>
      gl.drawArraysInstanced(args.uint(1), args.int(2), args.int(3), args.int(4)),
    ),
    DrawElements: (args) => drawElements(args),
    DrawElementsInstanced: (args) => drawElements(args, args.int(5)),
  };
}
