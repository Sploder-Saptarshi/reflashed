// A camera the movie runs: the stream plays in a <video>, and a picture is drawn from it when the player pulls one.

const HAS_PICTURE = 2;

export class Camera {
  track: MediaStreamTrack | null = null;
  isStarting = false;
  private video: HTMLVideoElement | null = null;
  /** There is a picture the player has not had. */
  private isFresh = false;
  private pulledTime = -1;
  private canvas: HTMLCanvasElement | null = null;
  private context: CanvasRenderingContext2D | null = null;

  constructor(
    readonly index: number,
    private readonly width: number,
    private readonly height: number,
    private readonly frameRate: number,
  ) {}

  get constraints(): MediaTrackConstraints {
    return {
      width: { ideal: this.width },
      height: { ideal: this.height },
      frameRate: { ideal: Math.max(1, this.frameRate) },
    };
  }

  async play(track: MediaStreamTrack): Promise<void> {
    const video = document.createElement('video');
    this.track = track;
    this.video = video;
    video.muted = true;
    video.playsInline = true;
    video.srcObject = new MediaStream([track]);

    const onPicture = () => {
      if (this.video === video) {
        this.isFresh = true;
        video.requestVideoFrameCallback(onPicture);
      }
    };

    // not in Firefox before 132
    video.requestVideoFrameCallback?.(onPicture);
    await video.play();
  }

  /** Returns the track, for someone to stop or keep. */
  detach(): MediaStreamTrack | null {
    const { track } = this;
    this.track = null;
    if (this.video) {
      this.video.srcObject = null;
      this.video = null;
    }

    this.isFresh = false;
    return track;
  }

  get hasNewPicture(): boolean {
    const { video } = this;
    if (!video || video.readyState < HAS_PICTURE) {
      return false;
    }

    const saysWhenNew = !!(video as Partial<HTMLVideoElement>).requestVideoFrameCallback;
    return saysWhenNew ? this.isFresh : video.currentTime !== this.pulledTime;
  }

  /** The picture as RGBA, the bottom row first: scaled to cover the size, the rest cut off on both sides. */
  pull(width: number, height: number): Uint8ClampedArray | null {
    const { video } = this;
    if (!video?.videoWidth) {
      return null;
    }

    this.isFresh = false;
    this.pulledTime = video.currentTime;

    const context = this.getContext(width, height);
    const scale = Math.max(width / video.videoWidth, height / video.videoHeight);
    const scaledWidth = video.videoWidth * scale;
    const scaledHeight = video.videoHeight * scale;

    context.setTransform(1, 0, 0, -1, 0, height);
    context.drawImage(
      video,
      (width - scaledWidth) / 2,
      (height - scaledHeight) / 2,
      scaledWidth,
      scaledHeight,
    );
    return context.getImageData(0, 0, width, height).data;
  }

  private getContext(width: number, height: number): CanvasRenderingContext2D {
    if (!this.context || this.canvas?.width !== width || this.canvas.height !== height) {
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      this.canvas = canvas;
      this.context = canvas.getContext('2d', { willReadFrequently: true, alpha: false })!;
    }

    return this.context;
  }
}
