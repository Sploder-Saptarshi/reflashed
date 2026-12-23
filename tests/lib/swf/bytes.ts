// Bytes and bits, in the order SWF files have them: numbers little-endian, bits from the top of each byte.

/** A list of bytes that grows. */
export class Bytes {
  private readonly bytes: number[] = [];

  get length(): number {
    return this.bytes.length;
  }

  u8(...values: number[]): this {
    this.bytes.push(...values.map((value) => value & 255));
    return this;
  }

  u16(...values: number[]): this {
    for (const value of values) {
      this.u8(value, value >> 8);
    }

    return this;
  }

  u32(...values: number[]): this {
    for (const value of values) {
      this.u16(value, value >> 16);
    }

    return this;
  }

  /** Zero-terminated UTF-8. */
  string(text: string): this {
    return this.append(new TextEncoder().encode(text)).u8(0);
  }

  append(...parts: Iterable<number>[]): this {
    for (const part of parts) {
      for (const byte of part) {
        this.bytes.push(byte);
      }
    }

    return this;
  }

  clear(): void {
    this.bytes.length = 0;
  }

  finish(): Uint8Array {
    return Uint8Array.from(this.bytes);
  }
}

/** How many bits each of these signed numbers needs. */
export function signedBits(...values: number[]): number {
  let bits = 1;
  while (values.some((value) => value < -(2 ** (bits - 1)) || value >= 2 ** (bits - 1))) {
    bits++;
  }

  return bits;
}

/** Numbers of any width, one after the other; the last byte is filled with zeros. */
export class Bits {
  private readonly bits: number[] = [];

  /** `value` in `width` bits; negative numbers in two's complement. */
  put(value: number, width: number): this {
    for (let i = width - 1; i >= 0; i--) {
      this.bits.push((value >> i) & 1);
    }

    return this;
  }

  /** The width in 5 bits, then the numbers in that many. */
  putSized(...values: number[]): this {
    const width = signedBits(...values);
    this.put(width, 5);
    for (const value of values) {
      this.put(value, width);
    }

    return this;
  }

  finish(): Uint8Array {
    const bytes = new Uint8Array(Math.ceil(this.bits.length / 8));
    this.bits.forEach((bit, i) => {
      bytes[i >> 3] |= bit << (7 - (i & 7));
    });
    return bytes;
  }
}
