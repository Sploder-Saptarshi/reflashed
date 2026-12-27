// The player's windows as windows of Windows 7, on About: its button, dragging, focus, links, what can be selected, and
// its end. modality.spec.ts has what it does to the player and the page around it.

import { Dialogs, drag, settled } from '../lib/dialogs';
import { expect, test } from '../lib/test';

test.use({ viewport: { width: 700, height: 500 } });

const PAGE = '<style>body { background: #8c5 }</style><p>Text of the page</p>';

let dialogs: Dialogs;

test.beforeEach(async ({ page, server }) => {
  dialogs = await Dialogs.open(page, server, PAGE);
  await dialogs.openAbout();
});

// measured against Adobe's and a recording of Windows 7 (docs/notes/menus-and-windows.md)
test("About has the size of Adobe's, its button that of Windows, and its last line ends before it", async () => {
  expect(await dialogs.body.evaluate((body) => [body.clientWidth, body.clientHeight])).toEqual([500, 117]);
  const button = (await dialogs.ok.boundingBox())!;
  expect([button.width, button.height]).toEqual([71, 23]);

  const line = await dialogs.body.locator('.fs-tm').evaluate((element) => {
    const span = element.firstElementChild!;
    return { rows: span.getClientRects().length, right: span.getBoundingClientRect().right };
  });
  expect(line.rows).toBe(1);
  expect(line.right).toBeLessThan(button.x + button.width);
});

test('OK goes down under the pointer and closes when let go', async ({ page }) => {
  /** Down, a button of Windows' has flat edges and its text a pixel right and down. */
  const look = () =>
    dialogs.ok.evaluate((button) => {
      const range = document.createRange();
      range.selectNodeContents(button);
      const outside = button.getBoundingClientRect();
      const text = range.getBoundingClientRect();
      return {
        text: [text.left - outside.left, text.top - outside.top],
        isDown: getComputedStyle(button).boxShadow.split('inset').length === 2,
      };
    });

  const up = await look();
  expect(up.isDown).toBe(false);
  const { x, y } = (await dialogs.ok.boundingBox())!;
  const over = [x + 30, y + 10] as const;
  const beside = [x + 30, y + 70] as const;
  await page.mouse.move(...over);
  await page.mouse.down();
  // flat, its text a pixel right and down
  expect(await look()).toMatchObject({ text: [up.text[0] + 1, up.text[1] + 1], isDown: true });

  await page.mouse.move(...beside);
  expect(await look()).toMatchObject({ isDown: false });
  await page.mouse.move(...over);
  expect(await look()).toMatchObject({ isDown: true });

  await page.mouse.move(...beside);
  await page.mouse.up();
  expect(await dialogs.isOpen()).toBe(true);
  await dialogs.ok.click();
  expect(await dialogs.isOpen()).toBe(false);
});

test('the X lights up under the pointer, also while the window is not the active one', async ({ page }) => {
  const x = dialogs.window.locator('.is-close');
  const light = () => x.evaluate((button) => Number(getComputedStyle(button, '::after').opacity));
  await page.getByText('Text of the page').click();
  expect(await dialogs.isActive()).toBe(false);
  expect(await light()).toBe(0);
  await x.hover();
  await expect.poll(light).toBe(1);
  await page.mouse.move(0, 0);
  await expect.poll(light).toBe(0);
  expect(await dialogs.isActive(), 'pointing at it does not wake the window').toBe(false);
});

test('the space bar presses OK', async ({ page }) => {
  await page.keyboard.down(' ');
  const shadow = await dialogs.ok.evaluate((button) => getComputedStyle(button).boxShadow);
  expect(shadow.split('inset')).toHaveLength(2);
  await page.keyboard.up(' ');
  expect(await dialogs.isOpen()).toBe(false);
});

test('OK has the focus, so Enter closes it', async ({ page }) => {
  expect(await dialogs.focused()).toBe('OK');
  await page.keyboard.press('Enter');
  expect(await dialogs.isOpen()).toBe(false);
});

test('the X closes it', async ({ page }) => {
  await page.locator('#flash-settings .is-close').click();
  expect(await dialogs.isOpen()).toBe(false);
});

test('only the title bar drags it, with the left button', async ({ page }) => {
  const [left, top, width, height] = await dialogs.box();
  await drag(page, [left + 100, top + 12], [37, -61]);
  const moved = [left + 37, top - 61, width, height];
  expect(await dialogs.box()).toEqual(moved);
  await page.mouse.move(300, 300);
  expect(await dialogs.box(), 'released').toEqual(moved);

  await drag(page, [moved[0] + 100, moved[1] + 60], [50, 50]);
  expect(await dialogs.box(), 'by its body').toEqual(moved);
  await drag(page, [moved[0] + 100, moved[1] + 12], [50, 28], { button: 'right' });
  expect(await dialogs.box(), 'by the right button').toEqual(moved);
});

test('Escape puts a dragged window back', async ({ page }) => {
  const box = await dialogs.box();
  await drag(page, [box[0] + 100, box[1] + 12], [40, 40], { release: false });
  await page.keyboard.press('Escape');
  expect(await dialogs.box()).toEqual(box);
  await page.mouse.move(200, 200);
  expect(await dialogs.box(), 'the drag is over').toEqual(box);
});

test('a part of it always stays on the page', async ({ page }) => {
  const [left, top, width] = await dialogs.box();
  await drag(page, [left + 100, top + 12], [-900, -900]);
  expect((await dialogs.box()).slice(0, 2)).toEqual([120 - width, 0]);

  await drag(page, [120 - 90, 12], [1200, 1200]);
  expect((await dialogs.box()).slice(0, 2)).toEqual([580, 476]);

  await page.setViewportSize({ width: 500, height: 400 });
  await expect.poll(async () => (await dialogs.box()).slice(0, 2), 'a smaller page').toEqual([380, 376]);
  await page.setViewportSize({ width: 700, height: 500 });
  await expect.poll(async () => (await dialogs.box()).slice(0, 2), 'and as before').toEqual([580, 476]);
});

test('its text cannot be selected', async ({ page }) => {
  const [left, top] = await dialogs.box();
  await drag(page, [left + 100, top + 60], [50, 50]);
  expect(await dialogs.selectedText()).toBe('');
  await page.mouse.dblclick(left + 100, top + 45);
  await page.keyboard.press('Control+a');
  expect(await dialogs.selectedText()).toBe('');
});

test('Tab stays inside', async ({ page }) => {
  const reached: (string | null)[] = [];
  for (let i = 0; i < 3; i++) {
    await page.keyboard.press('Tab');
    reached.push(await dialogs.focused());
  }

  expect(reached).toEqual(['reflashed.pages.dev', 'OK', 'reflashed.pages.dev']);
});

test('its link opens a new tab', async ({ page, context }) => {
  await context.route('https://reflashed.pages.dev/**', (route) =>
    route.fulfill({ contentType: 'text/html', body: 'site' }),
  );
  const address = page.url();
  const link = page.locator('a.fs-link');

  for (const follow of [() => link.click(), () => link.press('Enter')]) {
    const [tab] = await Promise.all([context.waitForEvent('page'), follow()]);
    await tab.waitForLoadState();
    expect(await tab.evaluate(() => [location.href, window.opener])).toEqual([
      'https://reflashed.pages.dev/',
      null,
    ]);
    await tab.close();
  }

  expect(page.url()).toBe(address);
  expect(await dialogs.isOpen()).toBe(true);
});

test('a closed window fades, out of the way', async ({ page }) => {
  await page.evaluate(() => window.FlashSettings!.close());
  expect(await dialogs.isOpen()).toBe(false);

  const closing = page.locator('#flash-settings-closing-host');
  expect(
    await closing.evaluate((host) => (host.shadowRoot!.firstElementChild as HTMLElement).style.pointerEvents),
  ).toBe('none');
  await expect(closing).toHaveCount(0);
});

test('Escape closes the settings', async ({ page }) => {
  await page.evaluate(() => {
    window.FlashSettings!.close();
    window.FlashSettings!.openHtml(null);
  });
  await page.keyboard.press('Escape');
  expect(await dialogs.isOpen()).toBe(false);
});

test("the context menu's text cannot be selected", async ({ page }) => {
  await page.evaluate(() => {
    window.FlashSettings!.close();
    void window.FlashContextMenu!.show(50, 50, [
      { id: '1', label: 'One' },
      { id: '2', label: 'Two', check: true, checked: true },
      { id: '3', label: 'Three' },
    ]);
  });
  await page.locator('#flash-ctxmenu-host [role=menu]').first().waitFor();
  await settled(page);
  await drag(page, [100, 62], [0, 40], { release: false });
  expect(await dialogs.selectedText()).toBe('');
});
