// Watches the sound of a page: every buffer that the player schedules, and the gaps between them. It can also stop the
// animation frames, as in a hidden tab, and the audio clock.

import type { ReflashedPlayer } from '../../src/element/player-element';

export interface SoundReport {
  /** Of the page's AudioContext. */
  state: string;
  /** Buffers scheduled since the last report, and the seconds of silence between them. */
  buffers: number;
  gap: number;
  /** The movie's frames, and the sound the player gave the host, so far. */
  frames: number;
  samples: number;
}

export interface SoundSpy {
  report(): SoundReport;
  hidePage(): void;
  showPage(): void;
  stopClock(): void;
}

declare global {
  interface Window {
    soundSpy: SoundSpy;
  }
}

/** Runs in the page, before Reflashed. */
export function installSoundSpy(): void {
  const contexts: AudioContext[] = [];
  let buffers = 0;
  let gap = 0;
  let end = 0;
  let stoppedAt: number | null = null;

  window.AudioContext = class extends AudioContext {
    constructor(options?: AudioContextOptions) {
      super(options);
      contexts.push(this);
    }

    override get currentTime() {
      return stoppedAt ?? super.currentTime;
    }
  };

  const { start } = AudioBufferSourceNode.prototype;
  AudioBufferSourceNode.prototype.start = function (when = 0, ...rest) {
    if (buffers && when > end + 0.001) {
      gap += when - end;
    }

    end = when + this.buffer!.duration;
    buffers++;
    start.call(this, when, ...rest);
  };

  const requestFrame = window.requestAnimationFrame.bind(window);
  const held: FrameRequestCallback[] = [];
  let isHidden = false;
  window.requestAnimationFrame = (callback) => {
    if (isHidden) {
      return held.push(callback);
    }

    return requestFrame((time) => {
      if (isHidden) {
        held.push(callback);
      } else {
        callback(time);
      }
    });
  };

  window.soundSpy = {
    report() {
      const player = document.querySelector<ReflashedPlayer>('reflashed-player')?.instance?.player;
      const report = {
        state: contexts.map((context) => context.state).join(),
        buffers,
        gap,
        frames: player?.frames ?? 0,
        samples: player?.host.stats().audioFrames ?? 0,
      };
      buffers = 0;
      gap = 0;
      return report;
    },
    hidePage: () => {
      isHidden = true;
    },
    showPage: () => {
      isHidden = false;
      held.splice(0).forEach(requestFrame);
    },
    stopClock: () => {
      stoppedAt = contexts[0].currentTime;
    },
  };
}

/** The page of the sound tests, for a movie with a sound without end. With #tell it logs a report every half second. */
export const soundPage = (movie = 'tone.swf') => `<!DOCTYPE html>
<script>
  (${installSoundSpy})();
  if (location.hash === '#tell') setInterval(() => console.log('sound ' + JSON.stringify(soundSpy.report())), 500);
</script>
<script src="/reflashed.js"></script>
<body>
<script>
  const player = Reflashed.createPlayer({ autoplay: 'on' });
  player.style.cssText = 'width: 320px; height: 240px';
  document.body.append(player);
  player.load('/movies/${movie}');
</script>`;
