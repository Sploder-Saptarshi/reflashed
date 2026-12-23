// A published camera in H.264 (platform/media/h264_publishing.c), on the browser's encoder (WebCodecs). Where there is none the player
// sends Sorenson H.263, as it does without H264VideoStreamSettings.

import { errorMessage, type HostContext, type HostImports } from '../context';

/** H.264 table A-1: the most macroblocks in a picture and in a second, by level (times ten). */
const LEVELS: [level: number, inPicture: number, inSecond: number][] = [
  [10, 99, 1485],
  [11, 396, 3000],
  [12, 396, 6000],
  [13, 396, 11880],
  [21, 792, 19800],
  [22, 1620, 20250],
  [30, 1620, 40500],
  [31, 3600, 108000],
  [32, 5120, 216000],
  [40, 8192, 245760],
  [50, 22080, 589824],
  [51, 36864, 983040],
];
const HIGHEST_LEVEL = 51;

/** Pictures in the encoder's queue from which on new ones are dropped. */
const MAX_QUEUED = 2;

// the first byte of an FLV video tag: a key frame or not, codec 7; the second: what follows
const FLV_KEY_FRAME = 0x17;
const FLV_INTER_FRAME = 0x27;
const FLV_DECODER_CONFIG = 0;
const FLV_PICTURE = 1;
const FLV_HEADER_SIZE = 5;

interface CameraSettings {
  profile: string;
  level: string;
  width: number;
  height: number;
  frameRate: number;
  /** Pictures from one key frame to the next. */
  keyFrameInterval: number;
  /** Bytes a second; 0: whatever the quality takes. */
  bandwidth: number;
  /** 0 to 100. */
  quality: number;
}

/** H.264 has even sizes only. */
const even = (size: number) => size & ~1;

/** What to ask the encoder for, the likeliest to be right first. */
function encoderConfigs(settings: CameraSettings): VideoEncoderConfig[] {
  const { frameRate, bandwidth } = settings;
  const width = even(settings.width);
  const height = even(settings.height);
  const macroblocks = ((width + 15) >> 4) * ((height + 15) >> 4);

  const [lowest] = LEVELS.find(
    ([, inPicture, inSecond]) => macroblocks <= inPicture && macroblocks * frameRate <= inSecond,
  ) ?? [HIGHEST_LEVEL];
  const asked = Math.round(parseFloat(settings.level.replace(/b$/i, '')) * 10) || 0;
  const levels = new Set([Math.max(asked, lowest), 31, HIGHEST_LEVEL].filter((level) => level >= lowest));

  const profile = /main/i.test(settings.profile) ? '4d40' : '42e0';
  const byQuality = width * height * frameRate * 0.12 * 2 ** (((settings.quality || 80) - 80) / 20);

  return [...levels].map((level) => ({
    codec: 'avc1.' + profile + level.toString(16).padStart(2, '0'),
    width,
    height,
    bitrate: Math.round(bandwidth > 0 ? bandwidth * 8 : byQuality),
    framerate: frameRate,
    latencyMode: 'realtime',
    bitrateMode: bandwidth > 0 ? 'constant' : 'variable',
    avc: { format: 'avc' },
  }));
}

function toBytes(source: AllowSharedBufferSource): Uint8Array {
  return ArrayBuffer.isView(source)
    ? new Uint8Array(source.buffer, source.byteOffset, source.byteLength)
    : new Uint8Array(source);
}

const isSame = (a: Uint8Array, b: Uint8Array | null) =>
  a.length === b?.length && a.every((byte, i) => byte === b[i]);

/** One camera's encoder. */
class Camera {
  /** FLV tag bodies, for the player to send. */
  readonly messages: { time: number; data: Uint8Array }[] = [];
  hasFailed = false;
  private encoder!: VideoEncoder;
  private readonly configs: VideoEncoderConfig[];
  /** The stream's AVCDecoderConfigurationRecord, once the first picture is out. */
  private decoderConfig: Uint8Array | null = null;
  private pictures = 0;
  private startTime: number | null = null;
  private readonly pixels: Uint8Array<ArrayBuffer>;

  constructor(
    private readonly settings: CameraSettings,
    readonly key: string,
    private readonly log: (text: string) => void,
  ) {
    this.configs = encoderConfigs(settings);
    this.pixels = new Uint8Array(even(settings.width) * even(settings.height) * 4);
    this.start();
  }

  /** `source`: BGRA, the bottom row first. Returns false where it cannot be encoded. */
  encode(source: Uint8Array, time: number): boolean {
    if (this.hasFailed) {
      return false;
    }

    // behind: this picture is dropped
    if (this.encoder.encodeQueueSize > MAX_QUEUED) {
      return true;
    }

    const width = even(this.settings.width);
    const height = even(this.settings.height);
    const stride = this.settings.width * 4;

    for (let y = 0; y < height; y++) {
      const start = (this.settings.height - 1 - y) * stride;
      this.pixels.set(source.subarray(start, start + width * 4), y * width * 4);
    }

    this.startTime ??= time;
    try {
      const frame = new VideoFrame(this.pixels, {
        format: 'BGRX',
        codedWidth: width,
        codedHeight: height,
        timestamp: (time - this.startTime) * 1000,
      });

      const keyFrame = this.pictures++ % Math.max(this.settings.keyFrameInterval, 1) === 0;
      this.encoder.encode(frame, { keyFrame });
      frame.close();
    } catch (e) {
      this.fail(e);
    }

    return !this.hasFailed;
  }

  close(): void {
    this.hasFailed = true;
    try {
      if (this.encoder.state !== 'closed') {
        this.encoder.close();
      }
    } catch {
      // closed by its own error
    }
  }

  private start(): void {
    const encoder: VideoEncoder = new VideoEncoder({
      error: (e) => {
        if (this.encoder === encoder) {
          this.fail(e);
        }
      },
      output: (chunk, metadata) => {
        if (this.encoder === encoder && !this.hasFailed) {
          this.receive(chunk, metadata?.decoderConfig?.description);
        }
      },
    });

    this.encoder = encoder;
    try {
      encoder.configure(this.configs.shift()!);
    } catch (e) {
      this.fail(e);
    }
  }

  /** Before the first picture is out another configuration may do. */
  private fail(e: unknown): void {
    if (this.hasFailed) {
      return;
    }

    if (!this.decoderConfig && this.configs.length) {
      this.pictures = 0;
      this.start();
      return;
    }

    this.close();
    this.log('[video] no H.264 encoder: ' + errorMessage(e));
  }

  private receive(chunk: EncodedVideoChunk, description?: AllowSharedBufferSource): void {
    const time = Math.round(chunk.timestamp / 1000) + (this.startTime ?? 0);

    const add = (kind: number, size: number, fill: (body: Uint8Array<ArrayBuffer>) => void) => {
      const data = new Uint8Array(FLV_HEADER_SIZE + size);
      data[0] = chunk.type === 'key' ? FLV_KEY_FRAME : FLV_INTER_FRAME;
      data[1] = kind;
      // the other three: a composition time of 0
      fill(data.subarray(FLV_HEADER_SIZE));
      this.messages.push({ time, data });
    };

    const config = description && toBytes(description);
    if (config && !isSame(config, this.decoderConfig)) {
      this.decoderConfig = config.slice();
      add(FLV_DECODER_CONFIG, config.length, (body) => body.set(config));
    }

    if (this.decoderConfig) {
      add(FLV_PICTURE, chunk.byteLength, (body) => chunk.copyTo(body));
    }
  }
}

export function createVideoEncoder({ memory, log }: HostContext) {
  /** By the address of the player's own object. */
  const cameras = new Map<number, Camera>();

  const closeCamera = (id: number) => {
    cameras.get(id)?.close();
    cameras.delete(id);
  };

  const imports: HostImports = {
    // `picture`: the player's VideoState { camera, width, height, frame rate (float), pixels, bytes a pixel }
    host_venc_frame: (
      id: number,
      profileAt: number,
      levelAt: number,
      picture: number,
      keyFrameInterval: number,
      bandwidth: number,
      quality: number,
      time: number,
    ) => {
      const [, width, height, , pixels, bytesPerPixel] = memory.int32(picture, 6);
      const frameRate = memory.float32(picture, 4)[3] || 15;

      if (typeof VideoEncoder === 'undefined' || bytesPerPixel !== 4 || even(width) < 2 || even(height) < 2) {
        return 0;
      }

      const settings: CameraSettings = {
        profile: memory.string(profileAt),
        level: memory.string(levelAt),
        width,
        height,
        frameRate,
        keyFrameInterval,
        bandwidth,
        quality,
      };
      const key = Object.values(settings).join();

      let camera = cameras.get(id);
      if (!camera || (camera.key !== key && !camera.hasFailed)) {
        camera?.close();
        camera = new Camera(settings, key, log);
        cameras.set(id, camera);
      }

      return Number(camera.encode(memory.bytes.subarray(pixels, pixels + width * height * 4), time));
    },

    // the next message's size and time; 0: none yet, -1: none any more
    host_venc_next: (id: number, timeAt: number) => {
      const camera = cameras.get(id);
      const message = camera?.messages[0];
      if (!message) {
        return !camera || camera.hasFailed ? -1 : 0;
      }

      memory.int32(timeAt)[0] = message.time;
      return message.data.length;
    },
    host_venc_take: (id: number, at: number) => memory.write(at, cameras.get(id)!.messages.shift()!.data),

    host_venc_close: closeCamera,
  };

  return {
    imports,
    close: () => [...cameras.keys()].forEach(closeCamera),
  };
}
