// The player's sound (Audio Queue output, apple/AudioToolbox/AudioQueue.m) on Web Audio: each stream's buffers follow
// one another on one AudioContext, at the player's own rate, so that they join without being resampled one by one.
//
// A context the browser will not start (autoplay blocked, a phone call on iOS) does not hold the movie up: the sound
// goes on unheard, on the page's clock, and is heard from where it is then as soon as the browser allows it.

import type { WasmMemory } from '../../../common/wasm-memory';
import type { HostContext, HostImports } from '../context';

const SAMPLE_RATE = 44100;

/** Events, anywhere in the page, after which the browser may allow sound. */
const WAKING_EVENTS = ['pointerdown', 'pointerup', 'touchend', 'keydown', 'visibilitychange'];
/** Milliseconds between two looks at whether the visitor has used the page around our frame, which sends no event. */
const ACTIVATION_CHECK = 250;
/** Milliseconds a running context's time may stand still. */
const STALL = 500;

interface Stream {
  sampleRate: number;
  channels: number;
  /** When what has been written so far ends, on the clock of the time. */
  end: number;
  isRunning: boolean;
  volume: number;
  gain: GainNode | null;
}

/** Interleaved samples in one of the player's formats, and what makes them -1 to 1. */
function readSamples(memory: WasmMemory, at: number, count: number, format: number) {
  switch (format) {
    case 1:
      return { samples: memory.float32(at, count), zero: 0, scale: 1 };
    case 2:
      return { samples: memory.int32(at, count), zero: 0, scale: 1 / 2 ** 31 };
    case 3:
      return { samples: memory.bytes.subarray(at, at + count), zero: 128, scale: 1 / 128 };
    default:
      return { samples: new Int16Array(memory.buffer, at, count), zero: 0, scale: 1 / 32768 };
  }
}

export function createAudio(context: HostContext, stats: () => { audioFrames?: number }) {
  const { memory, options } = context;
  const streams = new Map<number, Stream>();
  let lastId = 0;

  /** Undefined until the first sound; null where there is none. */
  let audioContext: AudioContext | null | undefined;
  /** What everything goes through: the page's volume control. */
  let master: GainNode | null = null;
  let volume = 1;
  let onHeard: (() => void) | null = null;

  const wake = () => {
    const isAsleep = audioContext && audioContext.state !== 'running' && audioContext.state !== 'closed';
    if (isAsleep && [...streams.values()].some((stream) => stream.isRunning)) {
      audioContext!.resume().catch(() => {});
    }
  };

  const getContext = (): AudioContext | null => {
    if (context.closed) {
      return null;
    }

    if (audioContext === undefined) {
      try {
        audioContext = options.audio === false ? null : new AudioContext({ sampleRate: SAMPLE_RATE });
      } catch {
        audioContext = null;
      }

      if (audioContext) {
        WAKING_EVENTS.forEach((type) => document.addEventListener(type, wake, true));
      }
    }

    return audioContext;
  };

  const getMaster = (audio: AudioContext): GainNode => {
    if (!master) {
      master = audio.createGain();
      master.gain.value = volume;
      master.connect(audio.destination);
    }

    return master;
  };

  // ---- the clock: the context's while it runs, the page's while it does not

  let isOnContextClock: boolean | null = null;
  let lastContextTime = -1;
  let lastContextTimeAt = 0;
  let lastActivationCheck = 0;

  /**
   * A context that says it runs while its time stands still (no sound device, or one that was unplugged) does not
   * count: the movie would wait for its sound for ever.
   */
  const isContextRunning = (audio: AudioContext | null): audio is AudioContext => {
    const now = performance.now();
    if (!audio) {
      return false;
    }

    if (audio.state !== 'running') {
      lastContextTime = -1;
      if (now - lastActivationCheck > ACTIVATION_CHECK && navigator.userActivation?.hasBeenActive) {
        lastActivationCheck = now;
        wake();
      }

      return false;
    }

    if (audio.currentTime !== lastContextTime) {
      lastContextTime = audio.currentTime;
      lastContextTimeAt = now;
    }

    return now - lastContextTimeAt < STALL;
  };

  /** Seconds. When the clock changes, every stream goes on from the new one's now: they count from different times. */
  const getTime = (): number => {
    const audio = getContext();
    const isRunning = isContextRunning(audio);
    const time = isRunning ? audio.currentTime : performance.now() / 1000;

    if (isRunning !== isOnContextClock) {
      if (isOnContextClock !== null) {
        streams.forEach((stream) => {
          stream.end = time;
        });
      }

      isOnContextClock = isRunning;
    }

    return time;
  };

  const heard = () => {
    if (!context.closed) {
      onHeard?.();
    }
  };

  const play = (stream: Stream, at: number, frames: number, format: number) => {
    const audio = getContext()!;
    const { channels } = stream;
    const { samples, zero, scale } = readSamples(memory, at, frames * channels, format);
    const buffer = audio.createBuffer(channels, frames, stream.sampleRate);

    for (let channel = 0; channel < channels; channel++) {
      const data = buffer.getChannelData(channel);
      for (let i = 0; i < frames; i++) {
        data[i] = (samples[i * channels + channel] - zero) * scale;
      }
    }

    if (!stream.gain) {
      stream.gain = audio.createGain();
      stream.gain.connect(getMaster(audio));
    }

    stream.gain.gain.value = stream.volume;

    const source = audio.createBufferSource();
    source.buffer = buffer;
    source.connect(stream.gain);
    source.onended = heard;
    source.start(stream.end);
  };

  const imports: HostImports = {
    host_audio_open: (sampleRate: number, channels: number) => {
      const id = ++lastId;
      streams.set(id, { sampleRate, channels, end: 0, isRunning: false, volume: 1, gain: null });
      return id;
    },

    host_audio_write: (id: number, at: number, frames: number, format: number) => {
      const stream = streams.get(id);
      if (!stream) {
        return;
      }

      // first the time: it may set the stream's end
      const time = getTime();
      stream.end = Math.max(stream.end, time);
      if (isOnContextClock) {
        play(stream, at, frames, format);
      }

      stream.end += frames / stream.sampleRate;

      const counters = stats();
      counters.audioFrames = (counters.audioFrames ?? 0) + frames;
    },

    // seconds until what has been written has been heard
    host_audio_ahead: (id: number) => {
      const stream = streams.get(id);
      if (!stream) {
        return 0;
      }

      const time = getTime();
      return Math.max(0, stream.end - time);
    },

    host_audio_run: (id: number, on: number) => {
      const stream = streams.get(id);
      if (stream) {
        stream.isRunning = !!on;
      }

      const audio = getContext();
      if (on && audio?.state === 'suspended') {
        audio.resume().catch(() => {});
      }
    },

    host_audio_volume: (id: number, value: number) => {
      const stream = streams.get(id);
      if (!stream) {
        return;
      }

      stream.volume = value;
      if (stream.gain) {
        stream.gain.gain.value = value;
      }
    },

    host_audio_close: (id: number) => {
      streams.get(id)?.gain?.disconnect();
      streams.delete(id);
    },
  };

  return {
    imports,

    /** 0 to 1. */
    setVolume: (value: number) => {
      volume = value;
      if (master) {
        master.gain.value = value;
      }
    },

    /** `listener` is called whenever a buffer has been heard: on time, also while the page is hidden. */
    setOnSound: (listener: () => void) => {
      onHeard = listener;
    },

    /** The sound ends now, not when what has been written runs out. */
    close: () => {
      onHeard = null;
      WAKING_EVENTS.forEach((type) => document.removeEventListener(type, wake, true));
      if (audioContext && audioContext.state !== 'closed') {
        audioContext.close().catch(() => {});
      }

      audioContext = null;
      streams.clear();
    },
  };
}
