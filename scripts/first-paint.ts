// Makes a page of the site (one with the header of the extension's pages) complete at its first paint: in the visitor's
// theme, with the header's pictures.

import { readFile } from 'node:fs/promises';
import { bundleText } from './bundle';
import { fromRoot } from './paths';

export async function readyAtFirstPaint(html: string): Promise<string> {
  const theme = await bundleText(fromRoot('site/first-paint.ts'), {}, { minify: true });
  const [head, header, rest] = cut(html, /<header>.*?<\/header>/s);
  const [before, styles, after] = cut(head, /<link\s+rel="stylesheet"/);
  return [
    before,
    `<script>${theme.trim()}</script>`,
    styles + after,
    await withPicturesInside(header),
    rest,
  ].join('');
}

function cut(html: string, what: RegExp): [string, string, string] {
  const found = what.exec(html);
  if (!found) {
    throw new Error(`a page of the site has no ${what}`);
  }
  return [html.slice(0, found.index), found[0], html.slice(found.index + found[0].length)];
}

/** A picture with an address of its own is missing until it is there, even from the browser's cache. These are small. */
async function withPicturesInside(header: string): Promise<string> {
  const pictures = [...header.matchAll(/src="([^"]+\.svg)"/g)].map(([, name]) => name);
  for (const name of pictures) {
    const svg = await readFile(fromRoot('extension', name));
    header = header.replace(`"${name}"`, `"data:image/svg+xml;base64,${svg.toString('base64')}"`);
  }
  return header;
}
