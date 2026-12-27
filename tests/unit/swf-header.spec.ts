// What the player learns from a movie's first bytes before it starts it (src/element/movie/swf-header.ts): the stage,
// the version and the first tags. The files are written here, by the SWF specification; zlib is Node's, and the LZMA
// stream is Python's.

import { deflateSync } from 'node:zlib';
import { expect, test } from '@playwright/test';
import { parse } from '../../src/element/movie/swf-header';
import { createRandom } from '../lib/random';
import { body, rect, swf, tag } from './lib/swf-head';

const FILE_ATTRIBUTES = 69;
const SET_BACKGROUND_COLOR = 9;
const AS3 = tag(FILE_ATTRIBUTES, [8, 0, 0, 0]);
const BLUE = tag(SET_BACKGROUND_COLOR, [0x33, 0x66, 0x99]);
const STAGE = rect(15, 0, 11000, 0, 8000);

/** `lzma.compress(body(STAGE, AS3, BLUE), FORMAT_ALONE)` in Python, without the 8 bytes of its size. */
const LZMA = Buffer.from('XQAAgAAAO//8phQWWnvhblDqPXzEpN/AuXWnrLvWXXnZ3uHN2v//3TcAAA==', 'base64');

const EXPECTED = {
  w: 550,
  h: 400,
  twips: [0, 11000, 0, 8000],
  version: 14,
  frameRate: 29.5,
  numFrames: 300,
  backgroundColor: '#336699',
  isActionScript3: true,
};

test('a plain, a zlib and an LZMA movie say the same', async () => {
  const content = body(STAGE, AS3, BLUE);
  expect(await parse(swf('FWS', 14, content))).toMatchObject({ ...EXPECTED, fmt: 'FWS' });
  expect(await parse(swf('CWS', 14, content, deflateSync(content)))).toMatchObject({
    ...EXPECTED,
    fmt: 'CWS',
  });

  // "ZWS", version, length uncompressed, length compressed, then 5 property bytes and the data
  const head = Buffer.from('ZWS\x0e\0\0\0\0\0\0\0\0', 'latin1');
  head.writeUInt32LE(8 + content.length, 4);
  head.writeUInt32LE(LZMA.length - 5, 8);
  const file = Buffer.concat([head, LZMA]);
  expect(await parse(file)).toMatchObject({
    ...EXPECTED,
    fmt: 'ZWS',
    uncompressedLength: 8 + content.length,
  });
});

test('takes the file as an ArrayBuffer too', async () => {
  const file = new Uint8Array(swf('FWS', 14, body(STAGE, AS3, BLUE)));
  expect(await parse(file.buffer)).toMatchObject(EXPECTED);
});

test('reads the start of a big compressed movie', async () => {
  const random = createRandom(1);
  const noise = Buffer.from(Array.from({ length: 100_000 }, () => random(256)));
  const content = body(STAGE, AS3, BLUE, tag(87, noise));
  const file = swf('CWS', 14, content, deflateSync(content));
  expect(await parse(file)).toMatchObject(EXPECTED);
  // and of one that has not all come yet, with less than the player would read
  expect(await parse(file.subarray(0, 100))).toMatchObject(EXPECTED);
});

test('a stage that does not start at 0, and one with no size', async () => {
  const moved = await parse(swf('FWS', 8, body(rect(16, -2000, 8000, -1000, 5000))));
  expect(moved).toMatchObject({ w: 500, h: 300, twips: [-2000, 8000, -1000, 5000] });

  // Flash Player gives such a movie 550 by 400
  const empty = await parse(swf('FWS', 8, body(rect(12, 0, 0, 0, 0))));
  expect(empty).toMatchObject({ w: 550, h: 400 });
});

test('a background color after long tags, and none', async () => {
  const later = body(STAGE, tag(77, Buffer.alloc(200)), tag(FILE_ATTRIBUTES, [0, 0, 0, 0], true), BLUE);
  expect(await parse(swf('FWS', 10, later))).toMatchObject({
    backgroundColor: '#336699',
    isActionScript3: false,
  });

  // one that only comes after the first frame is not the movie's start
  const second = body(STAGE, tag(1, []), BLUE);
  expect(await parse(swf('FWS', 10, second))).toMatchObject({ backgroundColor: null });
});

test('what is not a SWF, or too little of one, is null', async () => {
  const content = body(STAGE, AS3, BLUE);
  const file = swf('FWS', 14, content);

  expect(await parse(Buffer.from('<!DOCTYPE html><p>404</p>'))).toBeNull();
  expect(await parse(Buffer.alloc(0))).toBeNull();
  // the header ends after the frame count: 8 bytes, the RECT's 9 and 4
  for (let length = 0; length < 21; length++) {
    expect(await parse(file.subarray(0, length)), `${length} bytes`).toBeNull();
  }

  expect(await parse(file.subarray(0, 21))).toMatchObject({ w: 550, h: 400, backgroundColor: null });
});

test('a broken or hostile file is null or a header, never an exception', async () => {
  const content = body(STAGE, AS3, BLUE);
  // a compressed stream that is none
  expect(await parse(swf('CWS', 14, content, Buffer.from('not zlib at all')))).toBeNull();

  // a tag that claims to be 4 GB long
  const huge = tag(77, [], true);
  huge.writeUInt32LE(0xffffffff, 2);
  expect(await parse(swf('FWS', 14, body(STAGE, huge)))).toMatchObject({ w: 550, backgroundColor: null });

  // an LZMA movie that claims 4 GB, and holds nothing
  const zws = Buffer.alloc(40, 0xff);
  zws.write('ZWS');
  const header = await parse(zws);
  expect(header === null || header.w > 0).toBe(true);
});
