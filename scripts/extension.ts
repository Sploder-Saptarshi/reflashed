// build/extension: the browser extension, unpacked and as a zip, for
//
//   chrome       Chrome and Edge 112 and later      firefox      Firefox 121 and later
//   chrome95     Chrome 95 to 111                   firefox115   Firefox 115 to 120
//
// The older two have the player without wasm tail calls. To try one: chrome://extensions, Developer mode, Load
// unpacked; about:debugging in Firefox. AMO=1 adds what addons.mozilla.org asks for.

import { existsSync } from 'node:fs';
import { cp, readdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { LEAVE_ALONE } from '../extension/src/sites';
import { zipFolder } from './archive';
import { bundle, copyAssets } from './bundle';
import { copyNotices } from './notices';
import {
  EXTENSION_PACKAGES,
  EXTENSIONS,
  fromRoot,
  PLAYER_WASM,
  PLAYER_WASM_MT,
  PLAYER_WASM_NT,
} from './paths';

/** What the packages' manifests change in extension/manifest.json. */
interface Manifest {
  name: string;
  action: object;
  host_permissions: string[];
  content_security_policy: { extension_pages: string };
  web_accessible_resources: { resources: string[]; matches: string[] }[];
  minimum_chrome_version?: string;
  [key: string]: unknown;
}

interface Package {
  name: (typeof EXTENSION_PACKAGES)[number];
  tailCalls: boolean;
  /** The player with helper threads too, for its own player page. */
  threads?: boolean;
  /** Scripts of extension/src it does not need. */
  without: string[];
  manifest(manifest: Manifest): object;
}

/** Files the content scripts add to a page, where the browser cannot put them in itself. */
const PAGE_SCRIPTS = ['page.js', 'player/reflashed.js', 'player/js/*'];

const firefoxManifest =
  (minVersion: string) =>
  ({ minimum_chrome_version: _, ...manifest }: Manifest) => ({
    ...manifest,
    background: { scripts: ['background.js'] },
    web_accessible_resources: manifest.web_accessible_resources.map((entry) => ({
      ...entry,
      resources: [...entry.resources, ...PAGE_SCRIPTS],
    })),
    browser_specific_settings: {
      gecko: {
        id: 'reflashed@reflashed',
        strict_min_version: minVersion,
        // the first releases of Firefox 115 refuse an extension that has it
        ...(process.env.AMO ? { data_collection_permissions: { required: ['none'] } } : {}),
      },
    },
  });

/**
 * Its pages are cut off from other sites' (crossOriginIsolated), so that the player page may share memory with helper
 * threads. Firefox has no way to (bugzilla.mozilla.org 1673477).
 */
const isolatedManifest = (manifest: Manifest) => ({
  ...manifest,
  cross_origin_embedder_policy: { value: 'require-corp' },
  cross_origin_opener_policy: { value: 'same-origin' },
});

/** Manifest version 2: extension/src/oldchrome.ts says why. */
const chrome95Manifest = ({ action, host_permissions, ...manifest }: Manifest) => ({
  ...manifest,
  manifest_version: 2,
  minimum_chrome_version: '95',
  name: manifest.name + ' (Chrome 95-111)',
  browser_action: action,
  background: { scripts: ['oldchrome.js', 'background.js'], persistent: true },
  permissions: [
    'storage',
    'tabs',
    'webRequest',
    'webRequestBlocking',
    'declarativeNetRequest',
    'declarativeNetRequestWithHostAccess',
    ...host_permissions,
  ],
  content_security_policy: manifest.content_security_policy.extension_pages.replace(
    "'wasm-unsafe-eval'",
    "'unsafe-eval'",
  ),
  web_accessible_resources: [...manifest.web_accessible_resources[0].resources, ...PAGE_SCRIPTS],
  content_scripts: [
    {
      matches: ['<all_urls>'],
      exclude_matches: LEAVE_ALONE,
      all_frames: true,
      match_about_blank: true,
      run_at: 'document_start',
      js: ['oldchrome.js', 'bridge.js', 'legacy.js'],
    },
  ],
});

const PACKAGES: Package[] = [
  {
    name: 'chrome',
    tailCalls: true,
    threads: true,
    without: ['oldchrome', 'legacy'],
    manifest: isolatedManifest,
  },
  { name: 'firefox', tailCalls: true, without: ['oldchrome'], manifest: firefoxManifest('121.0') },
  { name: 'chrome95', tailCalls: false, without: [], manifest: chrome95Manifest },
  { name: 'firefox115', tailCalls: false, without: ['oldchrome'], manifest: firefoxManifest('115.0') },
];

/** The extension's scripts: those the manifest, its pages and the background script name. */
const ENTRIES = ['background', 'bridge', 'legacy', 'oldchrome', 'options', 'page', 'player', 'popup'];

export async function buildExtensions(): Promise<void> {
  const base = JSON.parse(await readFile(fromRoot('extension/manifest.json'), 'utf8')) as Manifest;
  const { version } = JSON.parse(await readFile(fromRoot('package.json'), 'utf8')) as { version: string };
  for (const pack of PACKAGES) {
    const wasm = pack.tailCalls ? PLAYER_WASM : PLAYER_WASM_NT;
    if (existsSync(wasm)) {
      await buildPackage(pack, wasm, { ...base, version });
    } else {
      console.log(`note: no ${wasm}: no package ${pack.name}`);
    }
  }
}

async function buildPackage(pack: Package, wasm: string, manifest: Manifest): Promise<void> {
  const out = path.join(EXTENSIONS, pack.name);
  const player = path.join(out, 'player');
  const entries = ENTRIES.filter((name) => !pack.without.includes(name));
  const withThreads = pack.threads && existsSync(PLAYER_WASM_MT) ? PLAYER_WASM_MT : undefined;
  if (pack.threads && !withThreads) {
    console.log(`note: no ${PLAYER_WASM_MT}: ${pack.name} paints with one thread`);
  }

  await bundle({
    outDir: out,
    entries: {
      ...Object.fromEntries(entries.map((name) => [name, fromRoot(`extension/src/${name}.ts`)])),
      'player/reflashed': fromRoot('src/element/index.ts'),
      'player/js/player': fromRoot('src/engine.ts'),
      ...(withThreads ? { 'player/js/helper': fromRoot('src/player/host/engine/helper-entry.ts') } : {}),
    },
    wasm: pack.tailCalls ? { withTailCalls: wasm, withThreads } : { withoutTailCalls: wasm },
  });
  await copyAssets(player);
  await copyNotices(out);
  await cp(wasm, path.join(player, 'assets', pack.tailCalls ? 'reflashed.wasm' : 'reflashed_nt.wasm'));
  if (withThreads) {
    await cp(withThreads, path.join(player, 'assets', 'reflashed_mt.wasm'));
  }
  await cp(fromRoot('extension/icons'), path.join(out, 'icons'), { recursive: true });
  await cp(fromRoot('extension/ui'), path.join(out, 'ui'), { recursive: true });

  for (const file of await readdir(fromRoot('extension/src'))) {
    if (file.endsWith('.css')) {
      await cp(fromRoot('extension/src', file), path.join(out, file));
    } else if (file.endsWith('.html')) {
      let html = await readFile(fromRoot('extension/src', file), 'utf8');
      if (pack.name === 'chrome95') {
        html = html.replace('<script', '<script src="oldchrome.js"></script><script');
      }

      await writeFile(path.join(out, file), html);
    }
  }

  await writeFile(path.join(out, 'manifest.json'), JSON.stringify(pack.manifest(manifest), null, 2) + '\n');
  await zipFolder(out, path.join(EXTENSIONS, `reflashed-${pack.name}.zip`));
}
