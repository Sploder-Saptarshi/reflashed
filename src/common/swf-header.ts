// What a SWF's header says: the stage's size, the frame rate and the first tags. Reads the beginning of the file only,
// whether it is plain (FWS), zlib (CWS) or LZMA (ZWS).

import { decodeLzma } from './lzma';

/** Pages see this (the element's `metadata`): the size and version have our names and those of Ruffle's metadata. */
export interface SwfHeader {
  /** The stage in pixels. */
  w: number;
  h: number;
  width: number;
  height: number;
  /** As stored: left, right, top, bottom. */
  twips: [number, number, number, number];
  version: number;
  swfVersion: number;
  frameRate: number;
  numFrames: number;
  fmt: 'FWS' | 'CWS' | 'ZWS';
  uncompressedLength: number;
  /** "#RRGGBB", or null when the movie sets none at its start. */
  backgroundColor: string | null;
  isActionScript3: boolean;
}

/** The stage Flash gives a movie whose header holds none. */
const DEFAULT_STAGE = { w: 550, h: 400 };

const HEAD_BYTES = 4096;
const COMPRESSED_HEAD_BYTES = 8192;

const Tag = { SetBackgroundColor: 9, FileAttributes: 69 };

const u32 = (b: Uint8Array, at: number) =>
  (b[at] | (b[at + 1] << 8) | (b[at + 2] << 16) | (b[at + 3] << 24)) >>> 0;

/** Never throws; null: not a SWF, or not readable. */
export async function parse(file: Uint8Array | ArrayBuffer): Promise<SwfHeader | null> {
  try {
    const bytes = file instanceof Uint8Array ? file : new Uint8Array(file);
    const fmt = String.fromCharCode(bytes[0], bytes[1], bytes[2]);
    if (fmt !== 'FWS' && fmt !== 'CWS' && fmt !== 'ZWS') {
      return null;
    }

    const uncompressedLength = u32(bytes, 4);
    let body: Uint8Array;
    if (fmt === 'FWS') {
      body = bytes.subarray(8);
    } else if (fmt === 'CWS') {
      body = await inflateHead(bytes.subarray(8, 8 + COMPRESSED_HEAD_BYTES));
    } else {
      body = decodeLzma(
        bytes.subarray(12, 12 + COMPRESSED_HEAD_BYTES),
        Math.min(HEAD_BYTES, uncompressedLength) || 40,
      );
    }

    const movie = readMovieHeader(body);
    if (!movie || movie.w < 1 || movie.h < 1) {
      return null;
    }

    const version = bytes[3];
    return {
      ...movie,
      width: movie.w,
      height: movie.h,
      version,
      swfVersion: version,
      fmt,
      uncompressedLength,
      ...readFirstTags(body, movie.end),
    };
  } catch {
    return null;
  }
}

/** The stage (a RECT: 5 bits say how many each of its four numbers has), frame rate and frame count. */
function readMovieHeader(b: Uint8Array) {
  const bits = b[0] >> 3;
  if (!bits || b.length < Math.ceil((5 + 4 * bits) / 8) + 4) {
    return null;
  }

  let bit = 5;
  const readSigned = () => {
    let value = 0;
    for (const end = bit + bits; bit < end; bit++) {
      value = value * 2 + ((b[bit >> 3] >> (7 - (bit & 7))) & 1);
    }

    return value >= 2 ** (bits - 1) ? value - 2 ** bits : value;
  };

  const left = readSigned();
  const right = readSigned();
  const top = readSigned();
  const bottom = readSigned();
  const at = Math.ceil(bit / 8);
  const size =
    right > left && bottom > top
      ? { w: Math.round((right - left) / 20), h: Math.round((bottom - top) / 20) }
      : DEFAULT_STAGE;

  return {
    ...size,
    twips: [left, right, top, bottom] as SwfHeader['twips'],
    frameRate: b[at + 1] + b[at] / 256,
    numFrames: b[at + 2] | (b[at + 3] << 8),
    end: at + 4,
  };
}

/** FileAttributes comes first, SetBackgroundColor soon after. */
function readFirstTags(b: Uint8Array, at: number) {
  let backgroundColor: string | null = null;
  let isActionScript3 = false;

  while (at + 2 <= b.length) {
    const head = b[at] | (b[at + 1] << 8);
    const tag = head >> 6;
    let length = head & 63;
    at += 2;
    if (length === 63) {
      if (at + 4 > b.length) {
        break;
      }

      length = u32(b, at);
      at += 4;
    }

    // End and ShowFrame
    if (tag < 2 || at + Math.min(length, 3) > b.length) {
      break;
    }

    if (tag === Tag.FileAttributes) {
      isActionScript3 = !!(b[at] & 8);
    } else if (tag === Tag.SetBackgroundColor) {
      const rgb = [...b.subarray(at, at + 3)];
      backgroundColor =
        '#' +
        rgb
          .map((v) => v.toString(16).padStart(2, '0'))
          .join('')
          .toUpperCase();
      break;
    }

    at += length;
  }

  return { backgroundColor, isActionScript3 };
}

/** The first part of a zlib stream, which may be cut off. */
async function inflateHead(compressed: Uint8Array): Promise<Uint8Array> {
  const stream = new DecompressionStream('deflate');
  const writer = stream.writable.getWriter();
  const reader = stream.readable.getReader();

  writer.write(compressed as BufferSource).catch(() => {});
  writer.close().catch(() => {});

  let out = new Uint8Array(0);
  try {
    while (out.length < HEAD_BYTES) {
      const { done, value } = await reader.read();
      if (done) {
        break;
      }

      const longer = new Uint8Array(out.length + value.length);
      longer.set(out);
      longer.set(value, out.length);
      out = longer;
    }
  } catch {
    // the cut end: what came before it is there
  }

  reader.cancel().catch(() => {});
  return out;
}
