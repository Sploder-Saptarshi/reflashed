// A microphone the movie runs. An AudioContext at the player's rate resamples; the samples wait in a ring buffer.

const BLOCK = 1024;
const RING_SECONDS = 2;

/** Runs in the audio thread: mixes the channels, and sends blocks of BLOCK samples. */
const WORKLET = `
registerProcessor('flash-microphone', class extends AudioWorkletProcessor {
  constructor() {
    super();
    this.block = new Float32Array(${BLOCK});
    this.filled = 0;
  }

  process([channels]) {
    const frames = channels && channels[0] ? channels[0].length : 0;
    for (let i = 0; i < frames; i++) {
      let sum = 0;
      for (const channel of channels) {
        sum += channel[i];
      }

      this.block[this.filled++] = sum / channels.length;
      if (this.filled === ${BLOCK}) {
        this.port.postMessage(this.block);
        this.block = new Float32Array(${BLOCK});
        this.filled = 0;
      }
    }

    return true;
  }
});`;

/** The samples that wait for the player; new ones push out the oldest. */
class Ring {
  private readonly samples: Float32Array;
  private written = 0;
  private read = 0;

  constructor(size: number) {
    this.samples = new Float32Array(size);
  }

  get length(): number {
    return this.written - this.read;
  }

  push(sample: number): void {
    const { length } = this.samples;
    this.samples[this.written++ % length] = sample;
    this.read = Math.max(this.read, this.written - length);
  }

  shift(): number {
    return this.samples[this.read++ % this.samples.length];
  }
}

/** Feeds a stream to `receive`: in the audio thread, or here where the page's policy forbids blob: scripts. */
async function createTap(audio: AudioContext, receive: (samples: Float32Array) => void) {
  try {
    const url = URL.createObjectURL(new Blob([WORKLET], { type: 'text/javascript' }));
    try {
      await audio.audioWorklet.addModule(url);
    } finally {
      URL.revokeObjectURL(url);
    }

    const node = new AudioWorkletNode(audio, 'flash-microphone');
    node.port.onmessage = ({ data }: MessageEvent<Float32Array>) => receive(data);
    return {
      node,
      close: () => {
        node.port.onmessage = null;
      },
    };
  } catch {
    const node = audio.createScriptProcessor(BLOCK, 1, 1);
    node.onaudioprocess = ({ inputBuffer }) => receive(inputBuffer.getChannelData(0));
    return {
      node,
      close: () => {
        node.onaudioprocess = null;
      },
    };
  }
}

function createSource(stream: MediaStream, sampleRate: number) {
  let audio = new AudioContext({ sampleRate });
  try {
    return { audio, source: audio.createMediaStreamSource(stream) };
  } catch {
    // Firefox joins only equal rates
    void audio.close();
    audio = new AudioContext();
    return { audio, source: audio.createMediaStreamSource(stream) };
  }
}

export class Microphone {
  track: MediaStreamTrack | null = null;
  isRunning = false;
  isStarting = false;
  private readonly ring: Ring;
  private audio: AudioContext | null = null;
  private disconnect: (() => void) | null = null;

  // resampling, when the context has another rate: the place of the next sample in the block, and the last one before
  // it
  private step = 1;
  private position = 0;
  private previous = 0;

  constructor(
    readonly index: number,
    private readonly sampleRate: number,
    readonly channels: number,
    public hasEchoCancellation: boolean,
  ) {
    this.ring = new Ring(Math.ceil(sampleRate * RING_SECONDS));
  }

  /** Frames that wait. */
  get available(): number {
    return this.ring.length;
  }

  get constraints(): MediaTrackConstraints {
    return {
      echoCancellation: this.hasEchoCancellation,
      noiseSuppression: this.hasEchoCancellation,
      autoGainControl: false,
    };
  }

  async listen(track: MediaStreamTrack): Promise<void> {
    this.track = track;

    const { audio, source } = createSource(new MediaStream([track]), this.sampleRate);
    this.audio = audio;
    this.step = audio.sampleRate / this.sampleRate;
    this.position = 0;
    this.previous = 0;

    const tap = await createTap(audio, (samples) => this.receive(samples));
    // stopped meanwhile
    if (this.audio !== audio) {
      tap.close();
      return;
    }

    // browsers run only what leads to the speakers
    const silence = audio.createGain();
    silence.gain.value = 0;
    source.connect(tap.node).connect(silence).connect(audio.destination);
    this.disconnect = () => {
      tap.close();
      tap.node.disconnect();
      source.disconnect();
    };

    if (audio.state === 'suspended') {
      audio.resume().catch(() => {});
    }
  }

  /** Returns the track, for someone to stop or keep. */
  detach(): MediaStreamTrack | null {
    const { track, audio } = this;
    this.track = this.audio = null;
    this.disconnect?.();
    this.disconnect = null;
    audio?.close().catch(() => {});
    return track;
  }

  /** Fills `output` with whole numbers up to `top`, each frame in all channels. */
  read(output: Int16Array | Int8Array, top: number): void {
    for (let i = 0; i < output.length; i += this.channels) {
      const sample = Math.max(-1, Math.min(1, this.ring.shift()));
      output.fill(Math.round(sample * top), i, i + this.channels);
    }
  }

  private receive(samples: Float32Array): void {
    if (!this.isRunning) {
      return;
    }

    if (this.step === 1) {
      samples.forEach((sample) => this.ring.push(sample));
      return;
    }

    for (; this.position < samples.length; this.position += this.step) {
      const i = Math.floor(this.position);
      const before = i ? samples[i - 1] : this.previous;
      this.ring.push(before + (samples[i] - before) * (this.position - i));
    }

    this.position -= samples.length;
    this.previous = samples[samples.length - 1];
  }
}
