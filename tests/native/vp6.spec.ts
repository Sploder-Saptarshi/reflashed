// The player's VP6 decoder alone against FFmpeg's: every frame of every VP6 video in Ruffle's movies must have the same
// YUV pixels; with alpha, picture and mask are two videos. More: VP6_MOVIES=a.swf:b.swf.

import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { inflateSync } from 'node:zlib';
import { expect, test } from '@playwright/test';
import { hasProgram, isMissing, link, NativeModule } from './link';

const MODULES =
  `DFrameR DSystemDependant DecompressVP6Dispatch FrameIni TokenEntropy boolhuff build cmisc context crecon
  deblock decodembs decodemode decodemv dering doptsystemdependant dquantize entropysetup gconst idctpart loopfilter
  on2_huffman on2_mem pb_globals postproc readtokens reconstruct-8B93F206F33747A0 simpledeblocker uoptsystemdependant
  vfwpbdll_if vp6_filters vp6c vputil yv12config yv12extend`.split(/\s+/);

// tags of a SWF, and codecs of its videos
const TAG_SPRITE = 39;
const TAG_VIDEO = 60;
const TAG_VIDEO_FRAME = 61;
const VP6 = 4;
const VP6_ALPHA = 5;

/** The converter to RGB, which nothing here needs. */
const NO_CONVERTER = 16;

/** Movies with VP6 video in Ruffle's test corpus (RUFFLE, see tests/ruffle/run.ts). */
function findMovies(): string[] {
  const { RUFFLE, VP6_MOVIES } = process.env;
  const corpus = RUFFLE ? path.join(RUFFLE, 'tests/tests/swfs') : null;
  const found =
    corpus && existsSync(corpus)
      ? readdirSync(corpus, { recursive: true, encoding: 'utf8' })
          .filter((file) => /vp6.*\.swf$/.test(file))
          .map((file) => path.join(corpus, file))
      : [];
  return [...found, ...(VP6_MOVIES?.split(':') ?? [])];
}

const movies = findMovies();

interface Video {
  codec: number;
  frames: Buffer[];
}

function readTags(file: string): Buffer | null {
  const swf = readFileSync(file);
  const tags = swf.subarray(8);
  switch (swf.toString('latin1', 0, 3)) {
    case 'FWS':
      return tags;
    case 'CWS':
      return inflateSync(tags);
    default:
      return null;
  }
}

function findVideos(file: string): Map<number, Video> {
  const videos = new Map<number, Video>();
  const tags = readTags(file);
  if (!tags) {
    return videos;
  }

  const rectBits = 5 + 4 * (tags[0] >> 3);
  let at = Math.ceil(rectBits / 8) + 4;
  while (at + 2 <= tags.length) {
    const header = tags.readUInt16LE(at);
    at += 2;
    let length = header & 63;
    if (length === 63) {
      length = tags.readUInt32LE(at);
      at += 4;
    }

    const tag = header >> 6;
    if (tag === TAG_SPRITE) {
      // its tags are read as if they were outside
      at += 4;
      continue;
    }

    if (tag === TAG_VIDEO) {
      videos.set(tags.readUInt16LE(at), { codec: tags[at + 9], frames: [] });
    } else if (tag === TAG_VIDEO_FRAME && length > 12) {
      videos.get(tags.readUInt16LE(at))?.frames.push(tags.subarray(at + 4, at + length));
    }

    at += length;
  }

  return videos;
}

const isKeyFrame = (frame: Buffer) => !(frame[0] & 0x80);

/** Gives the planes Y, V, U of each frame. */
function createDecoder(module: WebAssembly.Module): (frame: Buffer) => Buffer {
  const allocate = (size: number): number => native.allocate(size);
  const native = new NativeModule(
    module,
    {
      _Z13SMAllocPtrSetjh: (size, value) => {
        const start = allocate(size);
        native.bytes().fill(value, start, start + size);
        return start;
      },
      _Z10SMAllocPtrj: allocate,
      _Znam: allocate,
      exp: Math.exp,
      mach_absolute_time: () => 0n,
      _Z18OpenColorConverter25ColorConverter_ColorSpaceb: () => NO_CONVERTER,
    },
    true,
  );
  native.call('__wasm_call_ctors')();

  const names = native.names();
  const decoder = (name: string) =>
    native.call(names.find((exported) => exported.includes(`DecompressVP6${name}`))!);
  const handle = decoder('Open')();
  const planes = allocate(64);
  let width = 0;
  let height = 0;
  decoder('SetPostProcessLevel')(handle, 1, 0);

  return (frame) => {
    const input = allocate(frame.length + 16);
    native.bytes().set(frame, input);
    if (isKeyFrame(frame)) {
      const hasOffset = frame[0] & 1 || !(frame[1] & 6);
      const at = hasOffset ? 4 : 2;
      height = frame[at] * 16;
      width = frame[at + 1] * 16;
    }

    if (decoder('Frame')(handle, input, frame.length) !== 0) {
      return Buffer.alloc(0);
    }

    decoder('PostProcess')(handle, 0, width, height, 0, 0);
    decoder('GetYUVPlanes')(handle, planes, planes + 16, planes + 20, planes + 24);

    const view = new DataView(native.memory.buffer);
    const rows: Uint8Array[] = [];
    for (let plane = 0; plane < 3; plane++) {
      const half = plane ? 1 : 0;
      const start = view.getUint32(planes + 4 * plane, true);
      const stride = view.getInt32(planes + (plane ? 20 : 16), true);
      for (let y = 0; y < height >> half; y++) {
        const row = start + y * stride;
        rows.push(native.bytes().slice(row, row + (width >> half)));
      }
    }

    return Buffer.concat(rows);
  };
}

/** All frames as FFmpeg decodes them, from an FLV file. */
function decodeByFfmpeg(frames: Buffer[], folder: string): Buffer {
  const uint24 = (value: number) => Buffer.from([value >> 16, value >> 8, value]);
  const parts = [Buffer.from('464c5601010000000900000000', 'hex')];
  frames.forEach((frame, i) => {
    const time = i * 40;
    const tag = Buffer.concat([
      Buffer.from([9]),
      uint24(frame.length + 2),
      uint24(time),
      Buffer.from([time >>> 24, 0, 0, 0, isKeyFrame(frame) ? 0x14 : 0x24, 0]),
      frame,
    ]);
    const length = Buffer.alloc(4);
    length.writeUInt32BE(tag.length);
    parts.push(tag, length);
  });

  const file = path.join(folder, 'video.flv');
  writeFileSync(file, Buffer.concat(parts));
  return execFileSync(
    'ffmpeg',
    ['-v', 'error', '-i', file, '-fps_mode', 'passthrough', '-pix_fmt', 'yuv420p', '-f', 'rawvideo', '-'],
    { maxBuffer: 1 << 30 },
  );
}

/** The picture and the mask of frames with alpha: the first three bytes say how long the picture is. */
function split(frames: Buffer[]): { picture: Buffer[]; mask: Buffer[] } {
  const end = (frame: Buffer) => 3 + frame.readUIntBE(0, 3);
  return {
    picture: frames.map((frame) => frame.subarray(3, end(frame))),
    mask: frames.map((frame) => frame.subarray(end(frame))),
  };
}

test.skip(!!isMissing, String(isMissing));
test.skip(!movies.length, 'no VP6 movies: none in the Ruffle tree of RUFFLE, and VP6_MOVIES is not set');
test.skip(!hasProgram('ffmpeg'), 'ffmpeg is not installed');

test("the same pixels as FFmpeg's", () => {
  const module = link({ sources: ['media/codec_routines.c'], objects: MODULES });
  const folder = mkdtempSync(path.join(tmpdir(), 'reflashed-vp6-'));
  let videos = 0;

  const compare = (name: string, frames: Buffer[]) => {
    const decode = createDecoder(module);
    const wanted = decodeByFfmpeg(frames, folder);
    let at = 0;
    const different = frames.flatMap((frame, i) => {
      const got = decode(frame);
      const isSame = got.length > 0 && got.equals(wanted.subarray(at, at + got.length));
      at += got.length;
      return isSame ? [] : [i];
    });
    expect(different, `${name}: frames that differ`).toEqual([]);
    videos++;
  };

  try {
    for (const movie of movies) {
      for (const [id, { codec, frames }] of findVideos(movie)) {
        const name = `${path.basename(movie)}, video ${id}`;
        if (codec === VP6) {
          compare(name, frames);
        } else if (codec === VP6_ALPHA) {
          const { picture, mask } = split(frames);
          compare(`${name}, picture`, picture);
          compare(`${name}, mask`, mask);
        }
      }
    }
  } finally {
    rmSync(folder, { recursive: true, force: true });
  }

  expect(videos).toBeGreaterThan(0);
});
