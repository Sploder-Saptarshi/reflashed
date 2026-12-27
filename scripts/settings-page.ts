// settings.html of a site: the userscript's settings, made of the extension's options page.

import { cp, mkdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { bundleText } from './bundle';
import { readyAtFirstPaint } from './first-paint';
import { fromRoot } from './paths';

export async function buildSettingsPage(outDir: string, { minify = false } = {}): Promise<void> {
  const options = await readFile(fromRoot('extension/src/options.html'), 'utf8');
  const html = await readyAtFirstPaint(options);
  await mkdir(path.join(outDir, 'icons'), { recursive: true });
  await Promise.all([
    writeFile(path.join(outDir, 'settings.html'), html.replace('src="options.js"', 'src="settings.js"')),
    bundleText(fromRoot('site/settings.ts'), {}, { minify }).then((text) =>
      writeFile(path.join(outDir, 'settings.js'), text),
    ),
    cp(fromRoot('extension/src/ui.css'), path.join(outDir, 'ui.css')),
    cp(fromRoot('extension/ui'), path.join(outDir, 'ui'), { recursive: true }),
    ...['48.png', 'reflashed.svg'].map((icon) =>
      cp(fromRoot('extension/icons', icon), path.join(outDir, 'icons', icon)),
    ),
  ]);
}
