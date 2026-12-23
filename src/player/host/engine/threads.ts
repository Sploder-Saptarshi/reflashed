// ActionScript Workers (platform/system/worker_threads.c): threads of the player on wasm stacks of their own (JSPI). One runs at a time,
// until it finishes or parks in host_suspend, whose promise continues it.
//
// The page's own thread can wait for them too: once there are workers its calls go through WebAssembly.promising.

import type { PlayerFunction } from '../../options';
import { errorMessage, type HostContext, type HostImports } from '../context';
import { workerUse } from './worker-code';

/** Milliseconds the workers run before the page gets a turn. */
const TIME_SLICE = 8;
/** Frames for which the page's thread may wait when the movie may perhaps have workers: its first code may start one. */
const TRIAL_FRAMES = 60;
/** The errno that says there can be no thread. */
const EAGAIN = 35;
const LONGEST_TIMEOUT = 1e9;

const canSuspend = () =>
  typeof WebAssembly.Suspending === 'function' && typeof WebAssembly.promising === 'function';

export function createThreads(context: HostContext) {
  const { memory, options, log, startedAt } = context;
  const isAllowed = options.workers !== false && canSuspend();

  /** Threads that have not run yet. */
  const fresh = new Set<number>();
  /** Those that wait, and what continues them. */
  const parked = new Map<number, () => void>();
  /** Calls when the running thread stops. */
  let onStopped: (() => void) | null = null;

  let hasWorkers = false;
  let isPumping = false;
  let isKicked = false;
  let timer = 0;

  /**
   * Whether the movie has code that starts workers, which the page's thread may have to wait for. Others stay on the
   * browser's normal stack: calls into WebGL are dearer on one of JSPI's, and Chromium's heap profiler crashes there.
   */
  let usesWorkers = false;
  let trialFrames = 0;

  let isMainRunning = false;
  /** What stopped the player. */
  let failure: unknown = null;
  let runMainTimers: () => Promise<unknown> = async () => {};

  /** Its messages come sooner than a timeout's. */
  const channel = isAllowed ? new MessageChannel() : null;
  if (channel) {
    channel.port1.onmessage = () => {
      isKicked = false;
      pump().catch((e) => {
        failure ??= e;
      });
    };
  }

  /** Lets the workers run soon. */
  const kick = () => {
    if (!isKicked && hasWorkers && !context.closed) {
      isKicked = true;
      channel!.port2.postMessage(0);
    }
  };

  const threadStopped = () => {
    const listener = onStopped;
    onStopped = null;
    listener?.();
  };

  const startThread = async (id: number) => {
    try {
      await WebAssembly.promising(memory.exports.reflashed_thread_main)(id);
    } catch (e) {
      log('worker stopped: ' + ((e as Error).stack || errorMessage(e)));
      memory.exports.reflashed_thread_died(id);
    }

    threadStopped();
  };

  /** Runs the next thread until it stops; false when none wants to. */
  const runNext = async (): Promise<boolean> => {
    let start: (() => void) | undefined;
    const [id] = fresh;

    if (id !== undefined) {
      fresh.delete(id);
      start = () => void startThread(id);
    } else {
      const next: number = memory.exports.reflashed_thread_next();
      start = parked.get(next);
      parked.delete(next);
    }

    if (!start) {
      return false;
    }

    const stopped = new Promise<void>((resolve) => {
      onStopped = resolve;
    });

    start();
    await stopped;
    return true;
  };

  /** Comes back when the next sleeping thread is due. */
  const scheduleNext = () => {
    const due: number = memory.exports.reflashed_thread_due();
    clearTimeout(timer);
    if (due < 0) {
      return;
    }

    const delay = due - (performance.now() - startedAt);
    if (delay <= 1) {
      kick();
    } else {
      timer = window.setTimeout(kick, Math.min(delay, LONGEST_TIMEOUT));
    }
  };

  async function pump(): Promise<void> {
    if (isPumping || context.closed) {
      return;
    }

    isPumping = true;
    const end = performance.now() + TIME_SLICE;
    try {
      while (!context.closed && (await runNext())) {
        if (performance.now() >= end) {
          kick();
          break;
        }
      }

      // what the workers asked of the main thread
      if (!context.closed && !isMainRunning && memory.exports.fw_next_timer() <= context.now) {
        runMainTimers().catch((e) => {
          failure = e;
        });
      }
    } finally {
      isPumping = false;
    }

    if (!context.closed && !isKicked) {
      scheduleNext();
    }
  }

  const park = (id: number) =>
    new Promise<void>((resolve) => {
      parked.set(id, resolve);
      if (isPumping) {
        threadStopped();
      } else {
        kick();
      }
    });

  const noThreads = () => {
    throw new Error('no threads');
  };

  const promising = new Map<string, (...args: number[]) => Promise<number>>();

  /** Calls one of the player's functions, which may wait for a worker. */
  const callAndWait = async (name: string, args: number[]): Promise<number> => {
    let call = promising.get(name);
    if (!call) {
      call = WebAssembly.promising(memory.exports[name]);
      promising.set(name, call);
    }

    memory.exports.reflashed_main_may_wait(1);
    try {
      return await call(...args);
    } finally {
      memory.exports.reflashed_main_may_wait(0);
      threadStopped();
    }
  };

  /** Such a function when the page calls straight into it: ActionScript it runs cannot wait. */
  const withoutWaiting =
    (call: PlayerFunction): PlayerFunction =>
    (...args) => {
      if (!mayWait()) {
        return call(...args);
      }

      const before: number = memory.exports.reflashed_main_may_wait(0);
      try {
        return call(...args);
      } finally {
        memory.exports.reflashed_main_may_wait(before);
      }
    };

  const mayWait = () => hasWorkers || usesWorkers || trialFrames > 0;

  const imports: HostImports = {
    host_threads: () => Number(isAllowed),

    // the movie's code names createWorker
    host_thread_code: () => {
      if (isAllowed) {
        usesWorkers = true;
      }
    },

    host_thread_new: (id: number) => {
      hasWorkers = true;
      fresh.add(id);
      kick();
    },
    host_thread_wake: kick,
    // a timer of the main thread's has a new time
    host_wake_at: kick,

    // pthread_create for anything else: there is one thread
    host_thread_create: () => EAGAIN,

    host_suspend: (canSuspend() ? new WebAssembly.Suspending(park) : noThreads) as () => void,
  };

  return {
    imports,
    mayWait,
    callAndWait,
    withoutWaiting,

    get failure() {
      return failure;
    },
    get isMainRunning() {
      return isMainRunning;
    },

    /** `run`: a turn of the main thread for its timers only. */
    setMainTimers: (run: typeof runMainTimers) => {
      runMainTimers = run;
    },

    /** Runs a turn of the main thread that may wait. */
    runMain: async <T>(turn: () => Promise<T>): Promise<T> => {
      if (failure) {
        throw failure as Error;
      }

      isMainRunning = true;
      try {
        return await turn();
      } finally {
        isMainRunning = false;
        kick();
      }
    },

    /** Looks into the movie before it starts. */
    prepareFor: async (swf: Uint8Array) => {
      if (isAllowed) {
        const use = await workerUse(swf);
        usesWorkers = use === 'yes';
        trialFrames = use === 'perhaps' ? TRIAL_FRAMES : 0;
      }
    },

    /** The movie has drawn a frame. */
    countFrame: () => {
      if (trialFrames > 0) {
        trialFrames--;
      }
    },

    /** Nothing the browser keeps alive may point here any more: it would hold the player's memory. */
    close: () => {
      clearTimeout(timer);
      if (channel) {
        channel.port1.onmessage = null;
        channel.port1.close();
        channel.port2.close();
      }
    },
  };
}

export type Threads = ReturnType<typeof createThreads>;
