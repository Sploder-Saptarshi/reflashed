// H.264 on the browser's decoder (WebCodecs; codecs/h264aac.c, h264_hw*), when it decodes in hardware.
//
// Pictures are copied out as they arrive and wait in `ready` for the player's decode thread. Whatever goes wrong ends
// in `failure`: FFmpeg, in the player, then takes over.

import { errorMessage, type HostContext, type HostImports } from '../context';

/** Copies of pictures that wait for the player, at most. */
const MAX_READY = 4;
/** Pictures the decoder may hold besides those it needs to put them in order. */
const MAX_AHEAD = 12;
/** Milliseconds without a picture after which the decoder counts as stuck. */
const PATIENCE = 2000;
const MAX_SPARE_BUFFERS = 8;
const BASELINE_PROFILE = 66;

interface Picture {
  time: number;
  width: number;
  height: number;
  isNV12: boolean;
  /** Null while the copy is being made. */
  bytes: Uint8Array | null;
  size: number;
  /** Strides of Y and of U (NV12: UV), offsets of U and of V. */
  layout: [strideY: number, strideU: number, offsetU: number, offsetV: number];
}

/**
 * The browser gives RGB pictures (Firefox) or none we can read, whose colours are not Flash's: from then on no movie of
 * the page uses it.
 */
let givesUnusablePictures = false;

/** Copies' buffers, used again. */
class BufferPool {
  private readonly spare: Uint8Array<ArrayBuffer>[] = [];

  take(size: number): Uint8Array<ArrayBuffer> {
    const buffer = this.spare.pop();
    return buffer && buffer.length >= size && buffer.length <= 2 * size ? buffer : new Uint8Array(size);
  }

  giveBack(buffer: Uint8Array<ArrayBuffer>): void {
    this.spare.push(buffer);
    if (this.spare.length > MAX_SPARE_BUFFERS) {
      this.spare.shift();
    }
  }
}

class Stream {
  readonly ready: Picture[] = [];
  failure: unknown = null;
  /** Every picture is out, after end(). */
  isDone = false;
  private decoder: VideoDecoder | null = null;
  private config!: VideoDecoderConfig;
  /** Times of the pictures that are still in the decoder. */
  private pending: number[] = [];
  private lastPictureAt = performance.now();
  /** Pictures before it only lead to the one a seek asked for. */
  private firstTime = -Infinity;
  /** Counts seeks: what was asked before one no longer matters. */
  private generation = 0;
  private hasEnded = false;

  constructor(
    private readonly pool: BufferPool,
    /** Wakes the decode thread, which sleeps while nothing is there. */
    private readonly wake: () => void,
    private readonly log: (text: string) => void,
  ) {}

  /** `description`: the stream's AVCDecoderConfigurationRecord. */
  configure(description: Uint8Array<ArrayBuffer>, hardwareAcceleration: HardwareAcceleration): void {
    const [, profile, constraints, level] = description;
    const hex = (byte: number) => byte.toString(16).padStart(2, '0');

    this.config = {
      codec: 'avc1.' + hex(profile) + hex(constraints) + hex(level),
      description,
      hardwareAcceleration,
    };
    // nothing to put in order
    if (profile === BASELINE_PROFILE) {
      this.config.optimizeForLatency = true;
    }

    this.attempt(() => {
      this.decoder?.flush().catch(() => {});
      this.decoder ??= new VideoDecoder({
        error: (e) => this.fail(e),
        output: (frame) => void this.receive(frame),
      });
      this.decoder.configure(this.config);
    });
  }

  decode(data: Uint8Array<ArrayBuffer>, time: number, isKey: boolean): void {
    if (this.failure) {
      return;
    }

    this.hasEnded = this.isDone = false;
    this.pending.push(time);
    if (this.pending.length === 1) {
      this.lastPictureAt = performance.now();
    }

    this.attempt(() =>
      this.decoder!.decode(
        new EncodedVideoChunk({ type: isKey ? 'key' : 'delta', timestamp: time * 1000, data }),
      ),
    );
  }

  /** Whether it takes another picture; `reordered`: how many it needs to put them in order. */
  hasRoom(reordered: number): boolean {
    if (this.failure) {
      return false;
    }

    if (this.ready.length < MAX_READY && this.pending.length < reordered + MAX_AHEAD) {
      return true;
    }

    if (!this.ready.length && performance.now() - this.lastPictureAt > PATIENCE) {
      this.fail(new Error('no pictures'));
    }

    return false;
  }

  end(): void {
    if (this.failure) {
      return;
    }

    const { generation } = this;
    this.hasEnded = true;
    this.decoder!.flush().then(
      () => {
        if (generation === this.generation && this.hasEnded) {
          this.isDone = true;
          this.wake();
        }
      },
      () => {},
    );
  }

  seek(firstTime: number): void {
    this.firstTime = firstTime;
    this.generation++;
    this.ready.length = 0;
    this.pending = [];
    this.hasEnded = this.isDone = false;
    if (!this.failure) {
      this.attempt(() => {
        this.decoder!.reset();
        this.decoder!.configure(this.config);
      });
    }
  }

  close(): void {
    this.generation++;
    this.failure ??= new Error('closed');
    if (this.decoder && this.decoder.state !== 'closed') {
      this.decoder.close();
    }
  }

  private attempt(action: () => void): void {
    try {
      action();
    } catch (e) {
      this.fail(e);
    }
  }

  private fail(e: unknown): void {
    if (!this.failure) {
      this.failure = e || new Error('decoder');
      this.wake();
      this.log('[video] back to FFmpeg: ' + errorMessage(this.failure));
    }
  }

  private async receive(frame: VideoFrame): Promise<void> {
    const { generation } = this;
    const time = Math.round(frame.timestamp / 1000);

    this.lastPictureAt = performance.now();
    this.pending = this.pending.filter((other) => other > time);

    if (time < this.firstTime || this.failure) {
      frame.close();
      this.wake();
      return;
    }

    const picture: Picture = {
      time,
      width: frame.visibleRect!.width,
      height: frame.visibleRect!.height,
      isNV12: frame.format === 'NV12',
      bytes: null,
      size: 0,
      layout: [0, 0, 0, 0],
    };

    this.ready.push(picture);
    try {
      await this.copy(frame, picture);
    } catch (e) {
      if (generation === this.generation) {
        this.fail(e);
      }
    }

    // back to the decoder at once: it has only a few
    frame.close();
    if (generation === this.generation) {
      this.wake();
    }
  }

  private async copy(frame: VideoFrame, picture: Picture): Promise<void> {
    if (!picture.isNV12 && frame.format !== 'I420') {
      givesUnusablePictures = true;
      throw new Error('picture format ' + frame.format);
    }

    picture.size = frame.allocationSize();
    const bytes = this.pool.take(picture.size);
    const [y, u, v] = await frame.copyTo(bytes);

    if (y.offset) {
      throw new Error('picture layout');
    }

    picture.layout = [y.stride, u.stride, u.offset, picture.isNV12 ? 0 : v.offset];
    picture.bytes = bytes;
  }
}

/** The preference to ask the browser's decoder with; false: not to use it. */
function hardwarePreference(option: boolean | string | undefined): HardwareAcceleration | false {
  if (option === false || typeof VideoDecoder === 'undefined') {
    return false;
  }

  return option === 'any' ? 'no-preference' : 'prefer-hardware';
}

export function createVideoDecoder(context: HostContext) {
  const { memory, options, log } = context;
  const streams = new Map<number, Stream>();
  const pool = new BufferPool();
  const stats = { streams: 0, frames: 0 };
  let lastId = 0;

  // asked once, before any movie needs it
  let acceleration = hardwarePreference(options.hwVideo);
  if (acceleration) {
    VideoDecoder.isConfigSupported({
      codec: 'avc1.4d401f',
      codedWidth: 1280,
      codedHeight: 720,
      hardwareAcceleration: acceleration,
    }).then(
      ({ supported }) => {
        acceleration = supported ? acceleration : false;
      },
      () => {
        acceleration = false;
      },
    );
  }

  /** The decode thread's coroutine of each stream, once it waits for one. */
  const sleepers = new Map<number, number>();

  const closeStream = (id: number) => {
    const stream = streams.get(id);
    streams.delete(id);
    sleepers.delete(id);
    try {
      stream?.close();
    } catch {
      // closed by its own error
    }
  };

  const imports: HostImports = {
    host_vdec_open: () => {
      if (!acceleration || givesUnusablePictures) {
        return 0;
      }

      const id = ++lastId;
      const wake = () => {
        const coroutine = sleepers.get(id);
        if (coroutine && !context.closed) {
          memory.exports.reflashed_coro_wake(coroutine);
        }
      };

      streams.set(id, new Stream(pool, wake, log));
      stats.streams++;
      return id;
    },

    host_vdec_config: (id: number, at: number, length: number) =>
      streams.get(id)!.configure(memory.copy(at, length), acceleration || 'no-preference'),

    host_vdec_send: (id: number, at: number, length: number, time: number, isKey: number) =>
      streams.get(id)!.decode(memory.bytes.subarray(at, at + length), time, !!isKey),

    host_vdec_room: (id: number, reordered: number) => Number(streams.get(id)!.hasRoom(reordered)),

    // the next picture: 1 and what it is like, 0: wait, 2: there are no more, -1: failed
    host_vdec_take: (id: number, out: number, coroutine: number) => {
      const stream = streams.get(id)!;
      const [picture] = stream.ready;

      sleepers.set(id, coroutine);
      if (picture?.bytes) {
        const { time, width, height, isNV12, layout, size } = picture;
        memory.int32(out, 9).set([time, width, height, Number(isNV12), ...layout, size]);
        return 1;
      }

      if (stream.failure) {
        return -1;
      }

      return stream.isDone && !picture ? 2 : 0;
    },

    host_vdec_copy: (id: number, at: number) => {
      const { bytes, size } = streams.get(id)!.ready.shift()!;

      memory.write(at, bytes!.subarray(0, size));
      pool.giveBack(bytes as Uint8Array<ArrayBuffer>);
      stats.frames++;
    },

    host_vdec_end: (id: number) => streams.get(id)!.end(),
    host_vdec_seek: (id: number, firstTime: number) => streams.get(id)!.seek(firstTime),
    host_vdec_close: closeStream,
  };

  return {
    imports,
    stats,
    close: () => [...streams.keys()].forEach(closeStream),
  };
}
