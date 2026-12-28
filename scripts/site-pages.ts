// The site's pages: each file of site/pages is what one page holds, put into site/layout.html. Its first line names it:
// <!-- title: ... -->. Also the extensions they offer for download.

import { existsSync } from 'node:fs';
import { cp, mkdir, readdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { readyAtFirstPaint } from './first-paint';
import { highlightCode } from './highlight';
import { EXTENSION_PACKAGES, EXTENSIONS, fromRoot } from './paths';

export async function buildPages(outDir: string): Promise<void> {
  const layout = await readyAtFirstPaint(await readFile(fromRoot('site/layout.html'), 'utf8'));
  const pages = await readdir(fromRoot('site/pages'));
  // the self-hosting page lists the file that its download brings
  const config = (await readFile(fromRoot('site/reflashed-config.js'), 'utf8')).trimEnd();
  const listed = config.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;');
  await Promise.all(
    pages.map(async (name) => {
      const source = await readFile(fromRoot('site/pages', name), 'utf8');
      const title = /^<!-- title: (.+?) -->\n/.exec(source);
      if (!title) {
        throw new Error(`site/pages/${name} has no title line`);
      }

      const content = source
        .slice(title[0].length)
        .trimEnd()
        .replace('{config}', () => listed);
      // the page's own name is lit in the bar
      // self-hosting is reached from the downloads
      const inBar = name === 'selfhost.html' ? 'downloads.html' : name;
      const address = name === 'index.html' ? './' : inBar;
      const html = layout
        .replace('{title}', () => title[1])
        .replace(`<a href="${address}"`, `$& aria-current="page"`)
        .replace('{content}', () => highlightCode(content));
      await writeFile(path.join(outDir, name), html);
    }),
  );
}

export async function buildDownloads(outDir: string): Promise<void> {
  const downloads = path.join(outDir, 'downloads');
  await mkdir(downloads, { recursive: true });
  for (const name of EXTENSION_PACKAGES) {
    const zip = path.join(EXTENSIONS, `reflashed-${name}.zip`);
    if (existsSync(zip)) {
      await cp(zip, path.join(downloads, path.basename(zip)));
    } else {
      console.log(`note: no ${zip} (npm run build:extension): the Downloads page's link to it fails`);
    }
  }
}
