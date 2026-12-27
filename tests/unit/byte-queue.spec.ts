// The queue of the bytes that came in over HTTP and sockets and that the player takes as it has room
// (src/player/host/network/byte-queue.ts).

import { expect, test } from '@playwright/test';
import { WasmMemory } from '../../src/player/host/engine/memory';
import { ByteQueue } from '../../src/player/host/network/byte-queue';
import type { PlayerExports } from '../../src/player/options';

function createMemory(): WasmMemory {
  const memory = new WasmMemory();
  memory.exports = { memory: new WebAssembly.Memory({ initial: 1 }) } as unknown as PlayerExports;
  return memory;
}

test('gives the bytes back in order, however the chunks and the reads fall', () => {
  const memory = createMemory();
  const queue = new ByteQueue();
  const sent: number[] = [];
  const got: number[] = [];

  const push = (...bytes: number[]) => {
    sent.push(...bytes);
    queue.push(Uint8Array.from(bytes));
  };
  const read = (max: number) => {
    const at = 100;
    memory.bytes.fill(0xee);
    const moved = queue.moveTo(memory, at, max);
    expect(moved).toBeLessThanOrEqual(max);
    // nothing outside what it says it wrote
    expect([memory.bytes[at - 1], memory.bytes[at + moved]]).toEqual([0xee, 0xee]);
    got.push(...memory.copy(at, moved));
    expect(queue.length, 'bytes waiting').toBe(sent.length - got.length);
    return moved;
  };

  push(1, 2, 3);
  push();
  push(4, 5, 6, 7);
  expect(read(2)).toBe(2);
  expect(read(0)).toBe(0);
  expect(read(3)).toBe(3);
  push(8, 9);
  expect(read(100)).toBe(4);
  expect(read(100)).toBe(0);
  expect(got).toEqual(sent);
});
