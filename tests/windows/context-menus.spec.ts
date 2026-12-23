// The context menu against Flash Player 32's own. tests/movies/menus.txt has, item by item, what its projector showed for
// the same movies: the movie, the place of the right click, and the items: '|' a separator, '-' greyed, '*' checked.

import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import type { Page } from '@playwright/test';
import { fromRoot } from '../../scripts/paths';
import { openMovie, waitForFrames } from '../lib/stage';
import { expect, test } from '../lib/test';
import { menuMovies } from '../movies/src/menus';

interface Case {
  movie: string;
  x: number;
  y: number;
  items: string[];
}

const cases = readFileSync(fromRoot('tests/movies/menus.txt'), 'utf8')
  .split('\n')
  .filter(Boolean)
  .map((line): Case => {
    const [movie, place, items] = line.split('\t');
    const [x, y] = place.split(',').map(Number);
    return { movie, x, y, items: items === 'none' ? [] : items.split(' ; ') };
  });

const isActionScript3 = ({ movie }: Case) => movie.startsWith('b');

const hasHaxe = (() => {
  try {
    execFileSync('haxe', ['--version'], { stdio: 'ignore' });
    return true;
  } catch {
    return false;
  }
})();

let folder: string;

test.beforeAll(() => {
  folder = mkdtempSync(path.join(tmpdir(), 'menus-'));
  for (const [name, swf] of Object.entries(menuMovies())) {
    writeFileSync(path.join(folder, `${name}.swf`), swf);
  }

  if (hasHaxe) {
    const source = ['-cp', fromRoot('tests/movies/src'), '-main', 'Menus3'];
    for (const name of ['b0', 'b1', 'b2', 'b3', 'b4', 'b5']) {
      const swf = ['-swf', path.join(folder, `${name}.swf`), '-swf-version', '11.8'];
      execFileSync('haxe', [...swf, ...source, '-D', name]);
    }
  }
});
test.afterAll(() => rmSync(folder, { recursive: true, force: true }));

/** The open menu's items, written as in menus.txt. */
const menuItems = (page: Page) =>
  page.evaluate(() => {
    const menu = document.getElementById('flash-ctxmenu-host')?.shadowRoot;
    return [...(menu?.querySelectorAll('li') ?? [])].map((item) => {
      if (item.getAttribute('role') === 'separator') {
        return '|';
      }

      const label = item.querySelector(':scope > button, :scope > label') ?? item.firstChild;
      const isGreyed = item.getAttribute('aria-disabled') === 'true';
      const isChecked = !!item.querySelector(':scope > input:checked');
      return `${isGreyed ? '-' : ''}${label?.textContent}${isChecked ? '*' : ''}`;
    });
  });

for (const [i, one] of cases.entries()) {
  const { movie, x, y, items } = one;
  test(`${i + 1}: ${movie} at ${x},${y}`, async ({ page, server }) => {
    test.skip(isActionScript3(one) && !hasHaxe, 'needs haxe');
    server.folder('/menus/', folder);
    await openMovie(page, server, `/menus/${movie}.swf`);
    await waitForFrames(page);
    await page.waitForTimeout(500);

    await page.locator('#stage').click({ button: 'right', position: { x, y } });
    await page.waitForTimeout(500);
    expect(await menuItems(page)).toEqual(items);
  });
}
