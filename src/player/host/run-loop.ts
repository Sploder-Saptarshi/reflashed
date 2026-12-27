// The app's run loop, a turn at a time: straight through, or waiting for ActionScript Workers.

import type { HostContext } from './context';
import type { createThreads } from './engine/threads';
import type { createStorage } from './files/storage';
import type { createInput, PlayerCall } from './page/input';

export function createRunLoop(
  context: HostContext,
  input: ReturnType<typeof createInput>,
  storage: ReturnType<typeof createStorage>,
  threads: ReturnType<typeof createThreads>,
) {
  const { memory } = context;

  /**
   * One turn of the app's run loop, as the calls into the player that make it up: what the visitor did, timers and
   * sources, and the picture.
   */
  function* turn(timersOnly: boolean): Generator<PlayerCall, number, number> {
    if (!timersOnly) {
      yield* input.deliver();
    }

    yield ['fw_tick'];
    if (timersOnly) {
      return 0;
    }

    const result = yield ['fw_display_tick', context.now / 1000];
    storage.save();
    return result;
  }

  const runTurn = (timersOnly: boolean): number => {
    const calls = turn(timersOnly);
    let step = calls.next();
    while (!step.done) {
      const [name, ...args] = step.value;
      step = calls.next(memory.exports[name](...args));
    }

    return step.value;
  };

  const runWaitingTurn = (timersOnly: boolean): Promise<number> =>
    threads.runMain(async () => {
      const calls = turn(timersOnly);
      let step = calls.next();
      while (!step.done) {
        const [name, ...args] = step.value;
        step = calls.next(await threads.callAndWait(name, args));
      }

      if (!timersOnly && context.gl.stats.presents > 0) {
        threads.countFrame();
      }

      return step.value;
    });

  threads.setMainTimers(() => runWaitingTurn(true));

  /** One turn. A promise when the movie may have workers; it does nothing while the last turn still waits for one. */
  const frame = (timersOnly = false): number | Promise<number> | undefined => {
    if (!threads.mayWait()) {
      return runTurn(timersOnly);
    }

    return threads.isMainRunning ? undefined : runWaitingTurn(timersOnly);
  };

  return { frame };
}
