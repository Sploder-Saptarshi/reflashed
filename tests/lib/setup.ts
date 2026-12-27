// What the tests take, built from the sources as they are now into the run's folder. Each is a project of the config,
// which runs only if a test that takes it does.

import { execFileSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { test as setup } from '@playwright/test';
import { fromRoot, PLAYER_WASM } from '../../scripts/paths';
import { bundleTracePage } from '../ruffle/bundle';

/** scripts/build.ts, in a process of its own: it says what it did, and ends on a fault. */
function build(target: 'web' | 'site' | 'extension'): void {
  execFileSync(process.execPath, ['--import', 'tsx', fromRoot('scripts/build.ts'), target], {
    cwd: fromRoot(),
    stdio: 'inherit',
    env: { ...process.env, BROTLI_QUALITY: '1' },
  });
}

setup('build player', async () => {
  if (!existsSync(PLAYER_WASM)) {
    throw new Error(
      `no ${PLAYER_WASM}: build the native player first (docs/HOWTO.md), or say where it is with W or REFLASHED_WASM`,
    );
  }

  build('web');
  await bundleTracePage();
});

setup('build site', () => build('site'));

setup('build extension', () => build('extension'));
