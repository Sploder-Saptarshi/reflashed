// The context menu and the windows look the same, and do the same, whatever styles the page has: rules for every
// element with !important, what the page's root hands down, transforms and filters around the player.

import type { Page } from '@playwright/test';
import { PNG } from 'pngjs';
import { fromRoot } from '../../scripts/paths';
import type { MenuItem } from '../../src/windows/context-menu';
import { Dialogs, settled } from '../lib/dialogs';
import { expect, test } from '../lib/test';

test.use({ viewport: { width: 700, height: 420 } });

/** The page shows nothing of its own. */
const EMPTY_PAGE = `
html {
  background: #fff !important; border: 0 !important; padding: 0 !important; width: 0 !important; height: 0 !important;
  opacity: 1 !important; filter: none !important; transition: none !important }
html::before, html::after, body { display: none !important }`;

const ORDINARY = `
* { box-sizing: content-box }
div { padding: 9px; border: 3px solid red; opacity: .8; background: lime }
ul { list-style: square; margin: 30px; font-size: 30px }
li { float: left; padding: 10px; border: 1px solid; width: 50px; background: yellow }
li:before { content: "x" }
button { width: 300px; background: pink; margin: 5px; float: right }
label { font-weight: bold; margin: 9px; width: 20px; float: left }
input, select { display: none }
p, span, b { text-align: right; line-height: 40px; text-transform: uppercase }
.window { left: 0 !important }`;

const INHERITED = `
html, body {
  text-align: justify !important; text-transform: uppercase !important; letter-spacing: 3px !important;
  word-spacing: 9px !important; text-indent: 20px !important; font: italic bold 20px/40px serif !important;
  color: red !important; cursor: wait !important; text-shadow: 1px 1px red !important; white-space: pre !important;
  direction: rtl !important; visibility: hidden !important; color-scheme: dark; user-select: all; pointer-events: none }
${EMPTY_PAGE}`;

const EVERYTHING_IMPORTANT = `
*, *::before, *::after {
  all: unset !important; content: "x" !important; display: inline-block !important; float: right !important;
  position: relative !important; padding: 9px !important; margin: 7px !important; border: 3px solid red !important;
  background: lime !important; opacity: .5 !important; width: 50px !important; height: 30px !important;
  font: 30px serif !important; color: red !important; transform: rotate(9deg) !important; filter: invert(1) !important;
  animation: none !important; transition: all 3s !important; z-index: -1 !important; pointer-events: none !important;
  clip-path: inset(9px) !important }
#flash-settings, #flash-ctxmenu, .win7, .window, .title-bar, [role=menu], [popover], reflashed-window {
  display: none !important; visibility: hidden !important }
${EMPTY_PAGE}`;

const AROUND_THE_PLAYER = `
body {
  transform: scale(.5) rotate(20deg); filter: blur(3px); opacity: .4; overflow: hidden; height: 50px; contain: strict;
  z-index: 0 }`;

/** Web fonts that take the names of the installed ones, as sites have them for their own text. */
const OWN_FONTS = [
  'Segoe UI',
  'SegoeUI',
  'Noto Sans',
  'DejaVu Sans',
  'Microsoft Sans Serif',
  'MS Sans Serif',
  'Tahoma',
  'Arial',
  'Liberation Sans',
]
  .map(
    (family) => `@font-face { font-family: '${family}'; src: url(/page-fonts/LiberationMono-Regular.ttf) }`,
  )
  .join('\n');

const ITEMS: MenuItem[] = [
  { label: 'Zoom In' },
  { label: 'Zoom Out', enabled: false },
  { label: '100%', check: true, checked: true },
  { label: 'Show All', divider: true },
  {
    label: 'Quality',
    children: [
      { id: 'Low', label: 'Low', check: true },
      { id: 'High', label: 'High', check: true, checked: true },
    ],
    divider: true,
  },
  { label: 'Play', check: true },
  { label: 'Radio', group: 'g', checked: true, divider: true },
  { label: 'Settings...' },
];

/** Opens each window in turn; gives their pictures by name. */
async function pictures(page: Page, styles: string): Promise<Record<string, PNG>> {
  const taken: Record<string, PNG> = {};
  const picture = async (name: string, shown: string) => {
    await expect(page.locator(shown)).toBeVisible();
    await settled(page);
    taken[name] = PNG.sync.read(await page.screenshot());
  };

  await page.evaluate((css) => {
    const sheet = new CSSStyleSheet();
    sheet.replaceSync(css);
    document.adoptedStyleSheets = [sheet];
  }, styles);

  const picked = page.evaluate(
    (items) => window.FlashContextMenu!.show(20, 20, items).then((item) => item?.id),
    ITEMS,
  );
  // until the page's fonts, if it has any, are there to be used
  await page.evaluate(() => Promise.all([...document.fonts].map((face) => face.load().catch(() => {}))));
  await picture('menu', '#flash-ctxmenu-host [role=menu] >> nth=0');
  await page.mouse.move(60, 130);
  await picture('submenu', '#flash-ctxmenu-host [aria-haspopup] [role=menu]');

  const high = await page.evaluate(() => {
    const { shadowRoot } = document.getElementById('flash-ctxmenu-host')!;
    const { left, top } = shadowRoot!
      .querySelector('[aria-haspopup] [role=menu]')!
      .lastElementChild!.getBoundingClientRect();
    return { x: left + 20, y: top + 10 };
  });
  await page.mouse.move(high.x - 30, 130);
  await page.mouse.move(high.x, high.y);
  await page.mouse.down();
  await page.mouse.up();
  expect(await picked, 'the item clicked').toBe('High');

  // the chosen item has faded away
  await expect(page.locator('#flash-ctxmenu-picked-host')).toHaveCount(0);
  await page.mouse.move(690, 410);
  await page.evaluate(() => window.FlashSettings!.about(null));
  await picture('about', '#flash-settings-host .window');
  await page.evaluate(() => window.FlashSettings!.openHtml(null));
  await picture('settings', '#flash-settings-host .window');
  await page.evaluate(() => {
    window.FlashSettings!.close();
    void window.FlashSettings!.show(null, 4);
  });
  await expect(page.locator('#flash-settings-host .title-bar-text')).toHaveText('Reflashed Global Settings');
  await picture('global settings', '#flash-settings-host .window');

  await page.keyboard.press('Escape');
  await expect(page.locator('reflashed-window')).toHaveCount(0);
  return taken;
}

/** A focused button's glow breathes: that much does not count. */
const TOLERANCE = 6;

function differentPixels({ data: a }: PNG, { data: b }: PNG): number {
  let count = 0;
  for (let i = 0; i < a.length; i += 4) {
    if ([0, 1, 2].some((channel) => Math.abs(a[i + channel] - b[i + channel]) > TOLERANCE)) {
      count++;
    }
  }

  return count;
}

for (const { name, styles = '', headers = {}, tolerated = 0 } of [
  { name: 'ordinary rules', styles: ORDINARY },
  { name: 'web fonts named like installed ones', styles: OWN_FONTS },
  { name: 'inherited styles', styles: INHERITED },
  { name: 'everything with !important', styles: EVERYTHING_IMPORTANT },
  { name: 'effects around the player', styles: AROUND_THE_PLAYER },
  // a page that forbids pictures gets drawn ones, a little different
  {
    name: 'a content security policy',
    headers: { 'content-security-policy': "default-src 'self'" },
    tolerated: 150,
  },
]) {
  test(name, async ({ page, context, server }) => {
    server.folder('/page-fonts/', fromRoot('src/assets/fonts'));
    await Dialogs.open(page, server, '', headers);
    const styled = await pictures(page, styles);

    const plainPage = await context.newPage();
    server.page('/plain', '<!DOCTYPE html><script src="/js/player.js"></script>');
    await plainPage.goto(server.url('/plain'));
    const plain = await pictures(plainPage, '');

    for (const [window, picture] of Object.entries(styled)) {
      expect(differentPixels(plain[window], picture), window).toBeLessThanOrEqual(tolerated);
    }
  });
}

test('where the glass is only a tint, the page cannot colour it', async ({ page, server }) => {
  const dialogs = await Dialogs.open(page, server);
  await dialogs.openAbout();
  // as in a browser without the filter that draws the glass
  await dialogs.window.evaluate((window) => window.classList.remove('aero'));
  const before = PNG.sync.read(await page.screenshot());

  await page.addStyleTag({ content: 'html { --accent: red; --accent-inactive: red }' });
  expect(differentPixels(before, PNG.sync.read(await page.screenshot()))).toBe(0);
});
