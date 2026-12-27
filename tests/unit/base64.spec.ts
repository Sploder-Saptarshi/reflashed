// src/common/base64.ts, which carries stored files and the bytes of requests between worlds. Node's Buffer is the
// judge.

import { expect, test } from '@playwright/test';
import { fromBase64, toBase64 } from '../../src/common/base64';

// the text is made in pieces of 0x8000 bytes, which must join without padding between them
test('every byte value, and sizes around the pieces', () => {
  for (const length of [0, 1, 2, 3, 0x7fff, 0x8000, 0x8001, 200_000]) {
    const bytes = Uint8Array.from({ length }, (_, i) => (i * 7 + (i >> 8)) & 255);
    const text = Buffer.from(bytes).toString('base64');
    expect(toBase64(bytes) === text, `${length} bytes to text`).toBe(true);
    expect(Buffer.from(fromBase64(text)).equals(bytes), `${length} bytes and back`).toBe(true);
  }
});
