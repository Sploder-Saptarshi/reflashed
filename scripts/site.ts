// build/site: the player, the site's pages and serve.py, to put on a web server; and the same as a zip.

import { existsSync } from 'node:fs';
import { cp, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { brotli, brotliKept, listFiles, zipFolder } from './archive';
import { bundle, copyAssets, PLAYER_ENTRIES } from './bundle';
import { copyNotices } from './notices';
import { fromRoot, OUT, PLAYER_WASM, PLAYER_WASM_MT, PLAYER_WASM_NT, SITE } from './paths';
import { buildSettingsPage } from './settings-page';
import { buildDownloads, buildPages } from './site-pages';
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

  const withThreads = existsSync(PLAYER_WASM_MT) ? PLAYER_WASM_MT : undefined;
  if (!withThreads) {
    console.log(`note: no ${PLAYER_WASM_MT}: the player paints with one thread everywhere`);
  }

  await bundle({
    outDir: SITE,
    minify: true,
    entries: { ...PLAYER_ENTRIES, site: fromRoot('site/site.ts') },
    wasm: { withTailCalls: PLAYER_WASM, withoutTailCalls, withThreads },
  });
  await copyAssets(SITE);
  await buildSettingsPage(SITE, { minify: true });
  // what is copied as it is: not the sources of scripts and pages
  const isCopied = (file: string) => !/\.ts$|[\\/]layout\.html$|[\\/]pages$/.test(file);
  await cp(fromRoot('site'), SITE, { recursive: true, filter: isCopied });
  await buildPages(SITE);
  // the demo's window (7.css, MIT)
  await cp(fromRoot('node_modules/7.css/dist/7.scoped.css'), path.join(SITE, '7.scoped.css'));
  await cp(fromRoot('node_modules/7.css/LICENSE'), path.join(SITE, '7.css.LICENSE.txt'));
  // the loading screen's smoke (src/element/screen)
  await cp(fromRoot('src/element/screen/art/tint.webp'), path.join(SITE, 'img/tint.webp'));
  await buildDownloads(SITE);
  await copyNotices(SITE);
  await cp(fromRoot('extension/icons/reflashed.svg'), path.join(SITE, 'reflashed.svg'));
  for (const movie of DEMO_MOVIES) {
    await cp(fromRoot('tests/movies', movie), path.join(SITE, 'assets', movie));
  }

  const players = [
    [PLAYER_WASM, 'reflashed.wasm'],
    ...(withoutTailCalls ? [[withoutTailCalls, 'reflashed_nt.wasm']] : []),
    ...(withThreads ? [[withThreads, 'reflashed_mt.wasm']] : []),
  ];
  await Promise.all([
    // plain too: a host such as Cloudflare Pages does not serve the .br copy in its place
    ...players.map(([file, name]) => cp(file, path.join(SITE, 'assets', name))),
    ...players.map(async ([file, name]) =>
      writeFile(path.join(SITE, 'assets', name + '.br'), await brotliKept(file, 24)),
    ),
    ...(await listFiles(SITE)).filter((file) => COMPRESSED_TYPES.test(file)).map(addBrotliCopy),
  ]);

  await buildUserscript(path.join(SITE, 'reflashed.user.js'));
  await zipSelfHost();
  await zipFolder(SITE, path.join(OUT, 'reflashed-site.zip'), 'reflashed-site/');
}

/** What a website of one's own needs to serve: the player without this site's pages and movies. */
async function zipSelfHost(): Promise<void> {
  const wanted = /^(reflashed\.js|settings\.(html|js)|ui\.css|[\w.-]+\.txt$|(js|ui|icons|assets)[\\/])/;
  // of the brotli copies the players' only, which saves most: a host takes files of 25 MiB at most
  const extra = /\.map$|(?<!\.wasm)\.br$/;
  const movies = ['algorithmcrew.swf', ...DEMO_MOVIES].map((movie) => path.join('assets', movie));
  const config = await readFile(fromRoot('site/reflashed-config.js'), 'utf8');
  const zip = path.join(SITE, 'downloads/reflashed-selfhost.zip');
  await zipFolder(
    SITE,
    zip,
    'reflashed/',
    (file) => wanted.test(file) && !extra.test(file) && !movies.includes(file),
    // beside the folder, so that replacing it for an update keeps a site's choices
    { 'reflashed-config.js': config },
  );
}

async function addBrotliCopy(file: string): Promise<void> {
  const bytes = await readFile(path.join(SITE, file));
  const compressed = await brotli(bytes);
  if (compressed.length < bytes.length) {
    await writeFile(path.join(SITE, file + '.br'), compressed);
  }
}
