// The folder that a test run builds into and writes its results to.
//
// Not by way of scripts/paths.ts, which reads REFLASHED_OUT when it is loaded: the config sets it first.

import { existsSync, mkdirSync, readdirSync, rmSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const RUNS = fileURLToPath(new URL('../../build/runs', import.meta.url));

function isRunning(pid: number): boolean {
  try {
    process.kill(pid, 0);
    return true;
  } catch (e) {
    return (e as NodeJS.ErrnoException).code === 'EPERM';
  }
}

/** A new, empty folder for this process. Removes those of runs that are over: a failed one's results stay until now. */
export function newRunFolder(): string {
  for (const name of existsSync(RUNS) ? readdirSync(RUNS) : []) {
    if (Number(name) === process.pid || !isRunning(Number(name))) {
      rmSync(path.join(RUNS, name), { recursive: true, force: true });
    }
  }

  const folder = path.join(RUNS, String(process.pid));
  mkdirSync(folder, { recursive: true });
  return folder;
}
