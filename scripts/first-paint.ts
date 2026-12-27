// Puts site/first-paint.ts into the head of a page of the site, before its styles.

import { bundleText } from './bundle';
import { fromRoot } from './paths';

export async function readyAtFirstPaint(html: string): Promise<string> {
  const styles = /<link\s+rel="stylesheet"/;
  if (!styles.test(html)) {
    throw new Error('a page of the site has no styles');
  }

  const theme = await bundleText(fromRoot('site/first-paint.ts'), {}, { minify: true });
  return html.replace(styles, (link) => `<script>${theme.trim()}</script>${link}`);
}
