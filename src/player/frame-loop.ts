// Runs the player: a turn for each frame the browser shows, and on hidden pages too.

import type { Cleanup } from '../common/cleanup';
import type { FlashHost } from './host';

/** Longest time without a frame, in milliseconds, before the page counts as hidden. */
const HIDDEN_AFTER = 60;
/** The time between a hidden movie's frames. */
const HIDDEN_FRAME = 100;
const HIDDEN_CHECK = 500;

interface LoopOptions {
  host: FlashHost;
  isRunning: () => boolean;
  /** Before each turn. */
  beforeTurn: () => void;
  /** After each turn that drew. */
  onFrame: (isVisible: boolean) => void;
  /** After each turn; false: go no further. */
  afterTurn: () => boolean;
  onBusy: (milliseconds: number) => void;
  onError: (error: Error) => void;
}

export function createFrameLoop(
  { host, isRunning, beforeTurn, onFrame, afterTurn, onBusy, onError }: LoopOptions,
  cleanup: Cleanup,
) {
  let drawnAt = performance.now();
  let isTurning = false;

  /** `done` when the turn is over, which can be later: with ActionScript Workers it waits for them. */
  const turn = (timersOnly: boolean, done: () => void) => {
    const start = performance.now();
    beforeTurn();
    const result = host.frame(timersOnly);
    onBusy(performance.now() - start);

    if (result instanceof Promise) {
      return result.then(done);
    }

    done();
    return undefined;
  };

  const runTurn = async (timersOnly: boolean, done: () => void) => {
    try {
      // no `await` without need: the next frame would be asked for too late
      const waiting = turn(timersOnly, done);
      if (waiting) {
        await waiting;
      }
    } catch (e) {
      isTurning = false;
      onError(e as Error);
    }
  };

  let isAsked = false;

  /** One at a time: resume() right after pause() finds a frame still asked for, and must not start a second loop. */
  const nextFrame = () => {
    if (!isAsked) {
      isAsked = true;
      requestAnimationFrame(showFrame);
    }
  };

  const showFrame = () => {
    isAsked = false;
    if (!isRunning()) {
      return;
    }

    void runTurn(false, () => {
      drawnAt = performance.now();
      onFrame(true);
      if (afterTurn()) {
        nextFrame();
      }
    });
  };

  /**
   * A hidden page (another tab, a minimised window, a frame scrolled away) gets no animation frames, but a movie plays
   * on there in Flash Player: browsers drove a hidden plug-in about every 100 ms, so that its sound would not break up.
   * Here the sound drives it, whose events come on time, one for each buffer that has been heard; without sound a timer
   * does.
   */
  const keepGoing = () => {
    const idle = performance.now() - drawnAt;
    if (!isRunning() || isTurning || idle < HIDDEN_AFTER) {
      return;
    }

    const isFrame = idle >= HIDDEN_FRAME;
    isTurning = true;
    void runTurn(!isFrame, () => {
      isTurning = false;
      if (isFrame) {
        drawnAt = performance.now();
        onFrame(false);
      }

      afterTurn();
    });
  };

  host.setOnSound(keepGoing);
  const timer = setInterval(keepGoing, HIDDEN_CHECK);
  cleanup.add(() => clearInterval(timer));

  return { start: nextFrame };
}

export type FrameLoop = ReturnType<typeof createFrameLoop>;
