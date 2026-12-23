// Before all tests: is there something to test?

import { existsSync } from 'node:fs';
import path from 'node:path';
import { PLAYER_WASM, WEB } from '../../scripts/paths';
import { bundleTracePage } from '../ruffle/bundle';

export default async function setup(): Promise<void> {
  if (!existsSync(PLAYER_WASM)) {
    throw new Error(
      `no ${PLAYER_WASM}: build the native player first (docs/HOWTO.md), or say where it is with W or REFLASHED_WASM`,
    );
  }

  if (!existsSync(path.join(WEB, 'reflashed.js'))) {
    throw new Error(`no ${WEB}: npm run build`);
  }

  await bundleTracePage();
}
