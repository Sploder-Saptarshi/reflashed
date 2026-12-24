// The About window as a window of Windows 7: its button, dragging, focus, links, what can be selected, and its end.

import { ANIMATION, Dialogs, drag } from '../lib/dialogs';
import { expect, test } from '../lib/test';

test.use({ viewport: { width: 700, height: 500 } });

const PAGE = '<style>body { background: #8c5 }</style><p>Text of the page</p>';

let dialogs: Dialogs;

test.beforeEach(async ({ page, server }) => {
  dialogs = await Dialogs.open(page, server, PAGE);
  await dialogs.openAbout();
});

test('its size, and the focus on OK', async () => {
  const size = await dialogs.body.evaluate((body) => [body.clientWidth, body.clientHeight]);
  expect(size).toEqual([500, 117]);
  expect(await dialogs.focused()).toBe('OK');
});

test('OK goes down under the pointer and closes when let go', async ({ page }) => {
  const look = () =>
    dialogs.ok.evaluate((button) => {
      const range = document.createRange();
      range.selectNodeContents(button);
      const outside = button.getBoundingClientRect();
      const text = range.getBoundingClientRect();
      return {
        size: [outside.width, outside.height],
        text: [text.left - outside.left, text.top - outside.top],
        isDown: getComputedStyle(button).boxShadow.split('inset').length === 2,
      };
    });

  const up = await look();
  expect(up).toMatchObject({ size: [71, 23], isDown: false });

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
  await x.screenshot({ path: test.info().outputPath('lit.png') });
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

test('Enter closes it', async ({ page }) => {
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

test("the page's rules for text stay out", async ({ page }) => {
  await page.addStyleTag({
    content: `body p, body span {
      text-align: justify; line-height: 30px; margin-bottom: 25px; letter-spacing: 2px; text-transform: uppercase }`,
  });

  const text = page.locator('#flash-settings-host .fs-tm');
  const look = await text.evaluate((element) => {
    const { textAlign, lineHeight, textTransform } = getComputedStyle(element);
    const { width, right } = element.firstElementChild!.getBoundingClientRect();
    return {
      style: [textAlign, lineHeight, textTransform],
      lines: element.firstElementChild!.getClientRects().length,
      width,
      right,
    };
  });
  expect(look).toMatchObject({ style: ['start', '13px', 'none'], lines: 1 });
  expect(look.width).toBeLessThanOrEqual(430);

  const button = (await dialogs.ok.boundingBox())!;
  expect(look.right, "ends before the button's edge").toBeLessThan(button.x + button.width);
});

test('a closed window fades, out of the way', async ({ page }) => {
  await page.evaluate(() => window.FlashSettings!.close());
  expect(await dialogs.isOpen()).toBe(false);

  const closing = page.locator('#flash-settings-closing-host');
  expect(
    await closing.evaluate((host) => (host.shadowRoot!.firstElementChild as HTMLElement).style.pointerEvents),
  ).toBe('none');
  await page.waitForTimeout(ANIMATION + 50);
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
  await page.waitForTimeout(ANIMATION);
  await drag(page, [100, 62], [0, 40], { release: false });
  expect(await dialogs.selectedText()).toBe('');
});
