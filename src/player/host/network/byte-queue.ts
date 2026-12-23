// Bytes that came in and wait to be read: an HTTP answer's body, a socket's.

import type { WasmMemory } from '../engine/memory';

export class ByteQueue {
  private chunks: Uint8Array[] = [];

  /** Bytes waiting. */
  get length(): number {
    return this.chunks.reduce((sum, chunk) => sum + chunk.length, 0);
  }

  push(chunk: Uint8Array): void {
    if (chunk.length) {
      this.chunks.push(chunk);
    }
  }

  /** Moves up to `max` bytes into the player's memory; returns how many. */
  moveTo(memory: WasmMemory, at: number, max: number): number {
    let moved = 0;
    while (moved < max && this.chunks.length) {
      const [chunk] = this.chunks;
      const part = chunk.subarray(0, max - moved);

      memory.write(at + moved, part);
      moved += part.length;
      if (part.length === chunk.length) {
        this.chunks.shift();
      } else {
        this.chunks[0] = chunk.subarray(part.length);
      }
    }

    return moved;
  }
}
