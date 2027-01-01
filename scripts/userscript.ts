// build/reflashed.user.js: the player for userscript managers. It holds the scripts that every page needs; the rest
// comes from the site that npm run build:site makes, at REFLASHED_SITE (default: https://reflashed.pages.dev/).

import { mkdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { LEAVE_ALONE } from '../extension/src/sites';
import { bundleText } from './bundle';
import { fromRoot, USERSCRIPT } from './paths';

const { REFLASHED_SITE = 'https://reflashed.pages.dev/' } = process.env;

/** Managers take a new script when its version is higher: package.json's, then the minute of the build. */
function versionNow(version: string): string {
  const digits = new Date().toISOString().replace(/\D/g, '');
  return `${version}.${digits.slice(0, 8)}.${+digits.slice(8, 12)}`;
}

/** The managers' patterns are globs: there "*.site.com" is not site.com itself. */
const excluded = LEAVE_ALONE.flatMap((pattern) =>
  pattern.includes('://*.') ? [pattern, pattern.replace('://*.', '://')] : [pattern],
);

function header(site: string, version: string, icon: string): string {
  const facts: [name: string, value: string][] = [
    ['name', 'Reflashed'],
    ['author', 'logicLayer & Lily (ZesCrew2)'],
    ['namespace', site],
    ['version', versionNow(version)],
    ['description', 'Plays Flash movies and games on web pages, in place of Flash Player and Ruffle.'],
    ['icon', icon],
    ['homepageURL', site],
    ['license', 'MPL-2.0'],
    ['updateURL', site + 'reflashed.user.js'],
    ['downloadURL', site + 'reflashed.user.js'],
    ['match', 'http://*/*'],
    ['match', 'https://*/*'],
    ...excluded.map((pattern): [string, string] => ['exclude', pattern]),
    ['run-at', 'document-start'],
    // in the page's own world where that can be: @sandbox is Tampermonkey's word for it. No @inject-into: with `page`
    // Userscripts for Safari takes every GM function away, and with `auto` Tampermonkey in Firefox runs the script
    // where the page cannot read what it makes. Both Violentmonkey and Userscripts take `auto` when there is none
    ['sandbox', 'raw'],
    ['grant', 'unsafeWindow'],
    ['grant', 'GM_xmlhttpRequest'],
    ['grant', 'GM.xmlHttpRequest'],
    ['grant', 'GM_getValue'],
    ['grant', 'GM_setValue'],
    ['grant', 'GM_openInTab'],
    ['grant', 'GM_registerMenuCommand'],
    ['grant', 'GM.getValue'],
    ['grant', 'GM.setValue'],
    ['grant', 'GM.openInTab'],
    // movies load from anywhere, by Flash's rules (src/takeover/policy.ts)
    ['connect', new URL(site).hostname],
    ['connect', '*'],
  ];
  const lines = facts.map(([name, value]) => `// @${name.padEnd(14)} ${value}`);
  return ['// ==UserScript==', ...lines, '// ==/UserScript=='].join('\n');
}

export async function buildUserscript(file = USERSCRIPT, address = REFLASHED_SITE): Promise<void> {
  const site = address.replace(/\/?$/, '/');
  const { version } = JSON.parse(await readFile(fromRoot('package.json'), 'utf8')) as { version: string };
  const icon = (await readFile(fromRoot('extension/icons/48.png'))).toString('base64');
  const [page, element, script] = await Promise.all([
    bundleText(fromRoot('userscript/page.ts')),
    bundleText(fromRoot('src/element/index.ts')),
    bundleText(fromRoot('userscript/index.ts'), { SITE: JSON.stringify(site) }),
  ]);

  await mkdir(path.dirname(file), { recursive: true });
  await writeFile(
    file,
    `${header(site, version, 'data:image/png;base64,' + icon)}

// What runs in the page's own world. The managers' \`window\` is not the page's: it is given its own.
const runInPage = function (window, self, globalThis) {
${page}
${element}
};

${script}`,
  );
}
