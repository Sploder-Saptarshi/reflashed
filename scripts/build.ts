// Builds what runs in the browser, around the native player (native/build/all.sh makes that):
//
//   npm run build               build/web: the player and the test page, as the tests serve them
//   npm run build:site          build/site and build/reflashed-site.zip: to put on a web server
//   npm run build:extension     build/extension: Chrome and Firefox extensions, unpacked and zipped
//   npm run build:userscript    build/reflashed.user.js: for Tampermonkey, Violentmonkey, Greasemonkey and Userscripts
//
// W (or REFLASHED_WASM) says where the native build is: see paths.ts.

import { existsSync } from 'node:fs';
import { cp } from 'node:fs/promises';
import path from 'node:path';
import { bundle, copyAssets, PLAYER_ENTRIES } from './bundle';
import { buildExtensions } from './extension';
import { fromRoot, PLAYER_WASM, PLAYER_WASM_MT, PLAYER_WASM_NT, WEB } from './paths';
import { buildSettingsPage } from './settings-page';
import { buildSite } from './site';
import { buildUserscript } from './userscript';

async function buildWeb(): Promise<void> {
  await bundle({
    outDir: WEB,
    entries: { ...PLAYER_ENTRIES, 'js/testpage': fromRoot('src/testpage/index.ts') },
    wasm: {
      withTailCalls: existsSync(PLAYER_WASM) ? PLAYER_WASM : undefined,
      withoutTailCalls: existsSync(PLAYER_WASM_NT) ? PLAYER_WASM_NT : undefined,
      withThreads: existsSync(PLAYER_WASM_MT) ? PLAYER_WASM_MT : undefined,
    },
  });
  await copyAssets(WEB);
  await buildSettingsPage(WEB);
  await cp(fromRoot('src/testpage/index.html'), path.join(WEB, 'air.html'));
}

const targets: Record<string, () => Promise<void>> = {
  web: buildWeb,
  site: buildSite,
  extension: buildExtensions,
  userscript: buildUserscript,
};

const target = process.argv[2] ?? 'web';
if (!(target in targets)) {
  console.error(`usage: build.ts ${Object.keys(targets).join('|')}`);
  process.exit(2);
}

if (['site', 'extension'].includes(target) && !existsSync(PLAYER_WASM)) {
  console.error(
    `no ${PLAYER_WASM}: build it first (docs/HOWTO.md), or say where it is with W or REFLASHED_WASM`,
  );
  process.exit(1);
}

await targets[target]();
