// build/site: the player, the viewer, a demo page and serve.py, to put on a web server; and the same as a zip.

import { existsSync } from 'node:fs';
import { cp, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { brotli, listFiles, zipFolder } from './archive';
import { bundle, copyAssets, PLAYER_ENTRIES } from './bundle';
import { fromRoot, PLAYER_WASM, PLAYER_WASM_NT, SITE } from './paths';
import { buildSettingsPage } from './settings-page';
import { buildUserscript } from './userscript';

/** serve.py sends the brotli copies, as does any server set up for ready .br files; the others use the plain ones. */
const COMPRESSED_TYPES = /\.(js|css|json|ttf|html|svg)$/;

const DEMO_MOVIES = ['st3dtri60.swf', 'hover.swf'];

export async function buildSite(): Promise<void> {
  const withoutTailCalls = existsSync(PLAYER_WASM_NT) ? PLAYER_WASM_NT : undefined;
  if (!withoutTailCalls) {
    console.log(
      `note: no ${PLAYER_WASM_NT}: Chrome before 112, Firefox before 121 and Safari can't load the player`,
    );
  }

  await bundle({
    outDir: SITE,
    minify: true,
    entries: { ...PLAYER_ENTRIES, viewer: fromRoot('site/viewer.ts') },
    wasm: { withTailCalls: PLAYER_WASM, withoutTailCalls },
  });
  await copyAssets(SITE);
  await buildSettingsPage(SITE);
  await cp(fromRoot('site'), SITE, { recursive: true, filter: (file) => !file.endsWith('.ts') });
  await cp(fromRoot('extension/icons/reflashed.svg'), path.join(SITE, 'reflashed.svg'));
  for (const movie of DEMO_MOVIES) {
    await cp(fromRoot('tests/movies', movie), path.join(SITE, 'assets', movie));
  }

  const players = [
    [PLAYER_WASM, 'reflashed.wasm'],
    ...(withoutTailCalls ? [[withoutTailCalls, 'reflashed_nt.wasm']] : []),
  ];
  await Promise.all([
    // plain too: a host such as Cloudflare Pages does not serve the .br copy in its place
    ...players.map(([file, name]) => cp(file, path.join(SITE, 'assets', name))),
    ...players.map(async ([file, name]) =>
      writeFile(path.join(SITE, 'assets', name + '.br'), await brotli(await readFile(file), 24)),
    ),
    ...(await listFiles(SITE)).filter((file) => COMPRESSED_TYPES.test(file)).map(addBrotliCopy),
  ]);

  await buildUserscript(path.join(SITE, 'reflashed.user.js'));
  await zipFolder(SITE, fromRoot('build/reflashed-site.zip'), 'reflashed-site/');
}

async function addBrotliCopy(file: string): Promise<void> {
  const bytes = await readFile(path.join(SITE, file));
  const compressed = await brotli(bytes);
  if (compressed.length < bytes.length) {
    await writeFile(path.join(SITE, file + '.br'), compressed);
  }
}
