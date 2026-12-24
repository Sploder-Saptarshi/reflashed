// The site's pages: each file of site/pages is what one page holds, put into site/layout.html. Its first line names it:
// <!-- title: ... -->. Also the extensions they offer for download.

import { existsSync } from 'node:fs';
import { cp, mkdir, readdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { EXTENSIONS, fromRoot } from './paths';

export async function buildPages(outDir: string): Promise<void> {
  const layout = await readFile(fromRoot('site/layout.html'), 'utf8');
  const pages = await readdir(fromRoot('site/pages'));
  await Promise.all(
    pages.map(async (name) => {
      const source = await readFile(fromRoot('site/pages', name), 'utf8');
      const title = /^<!-- title: (.+?) -->\n/.exec(source);
      if (!title) {
        throw new Error(`site/pages/${name} has no title line`);
      }

      const content = source.slice(title[0].length).trimEnd();
      const html = layout.replace('{title}', () => title[1]).replace('{content}', () => content);
      await writeFile(path.join(outDir, name), html);
    }),
  );
}

export async function buildDownloads(outDir: string): Promise<void> {
  const downloads = path.join(outDir, 'downloads');
  await mkdir(downloads, { recursive: true });
  for (const name of ['chrome', 'chrome95', 'firefox', 'firefox115']) {
    const zip = path.join(EXTENSIONS, `reflashed-${name}.zip`);
    if (existsSync(zip)) {
      await cp(zip, path.join(downloads, path.basename(zip)));
    } else {
      console.log(`note: no ${zip} (npm run build:extension): the Downloads page's link to it fails`);
    }
  }
}
