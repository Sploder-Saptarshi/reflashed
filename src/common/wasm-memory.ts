// The player's wasm memory, as its C code passes things in it: pointers to NUL-terminated UTF-8, arrays, bytes with a
// length.

/** What the memory's owner needs of the wasm's exports. */
export interface MemoryExports {
  memory: WebAssembly.Memory;
  malloc(size: number): number;
  free(at: number): void;
}

const encoder = new TextEncoder();
const decoder = new TextDecoder();

export const encodeText = (text: string): Uint8Array<ArrayBuffer> => encoder.encode(text);
export const decodeText = (bytes: Uint8Array): string => decoder.decode(bytes);

const createViews = (buffer: ArrayBuffer) => ({
  bytes: new Uint8Array(buffer),
  uint32s: new Uint32Array(buffer),
  float32s: new Float32Array(buffer),
});

export class WasmMemory<Exports extends MemoryExports = MemoryExports> {
  /** The wasm's exports; there once it is instantiated. */
  exports!: Exports;
  private views = createViews(new ArrayBuffer(0));

  get buffer(): ArrayBuffer {
    return this.exports.memory.buffer;
  }

  /** All of it. Not to be kept: growing the memory detaches it. */
  get bytes(): Uint8Array<ArrayBuffer> {
    return this.current.bytes;
  }

  /** All of it as numbers, by address / 4. Not to be kept either. */
  get uint32s(): Uint32Array {
    return this.current.uint32s;
  }

  get float32s(): Float32Array {
    return this.current.float32s;
  }

  /** A copy of `length` bytes. */
  copy(at: number, length: number): Uint8Array<ArrayBuffer> {
    return this.bytes.slice(at, at + length);
  }

  write(at: number, bytes: Uint8Array): void {
    this.bytes.set(bytes, at);
  }

  int32(at: number, length = 1): Int32Array {
    return new Int32Array(this.buffer, at, length);
  }

  uint32(at: number, length = 1): Uint32Array {
    return new Uint32Array(this.buffer, at, length);
  }

  uint16(at: number, length: number): Uint16Array {
    return new Uint16Array(this.buffer, at, length);
  }

  float32(at: number, length: number): Float32Array {
    return new Float32Array(this.buffer, at, length);
  }

  /** The text of a `char *`. */
  string(at: number): string {
    if (!at) {
      return '';
    }

    return this.text(at, this.bytes.indexOf(0, at) - at);
  }

  /** The text of a pointer and a length. */
  text(at: number, length: number): string {
    // a copy, because Firefox's TextDecoder does not read shared memory
    return decodeText(this.isShared ? this.copy(at, length) : this.bytes.subarray(at, at + length));
  }

  /** The text of a pointer and a length in UTF-16 units. */
  utf16(at: number, length: number): string {
    return new TextDecoder('utf-16le').decode(this.copy(at, 2 * length));
  }

  /** Into a `char[size]`, cut to fit. */
  writeString(at: number, size: number, text: string): void {
    const bytes = encodeText(text);
    const length = Math.min(bytes.length, size - 1);

    this.write(at, bytes.subarray(0, length));
    this.bytes[at + length] = 0;
  }

  /** reflashed_mt.wasm's is. Some of the browser's functions take no view of it, and then need a copy. */
  private get isShared(): boolean {
    return !(this.buffer instanceof ArrayBuffer);
  }

  private get current() {
    if (this.views.bytes.buffer !== this.buffer) {
      this.views = createViews(this.buffer);
    }

    return this.views;
  }

  /** A malloc()ed copy, which the player frees. */
  allocate(bytes: Uint8Array): number {
    const at = this.exports.malloc(bytes.length || 1);
    this.write(at, bytes);
    return at;
  }

  allocateString(text: string): number {
    return this.allocate(encodeText(text + '\0'));
  }

  /** Runs `use` with a temporary `char *`. */
  withString<T>(text: string, use: (at: number) => T): T {
    const at = this.allocateString(text);
    try {
      return use(at);
    } finally {
      this.exports.free(at);
    }
  }
}
