// Pages as sites have them, made for the plug-in: how their scripts find the movie and call it, and what old libraries do
// to the browser's own functions. The expected answers are those of Adobe's plug-in 32.0.0.465 in Pale Moon.

import type { Page } from '@playwright/test';
import type { TestServer } from '../lib/server';
import { expect, test } from '../lib/test';

const HEAD = `<!DOCTYPE html>
<script>window.Reflashed = { config: { autoplay: 'on' } };</script>`;
const SCRIPT = '<script src="/reflashed.js"></script>';
const EMBED = `<embed id="clip" name="clip" src="/movies/pageapi.swf" type="application/x-shockwave-flash"
  allowscriptaccess="always" width="200" height="100">`;

type Methods = Record<string, (...args: unknown[]) => unknown>;
declare global {
  interface Window {
    clip: Methods;
  }
}

async function open(page: Page, server: TestServer, body: string, head = HEAD + SCRIPT): Promise<void> {
  server.page('/site/page.html', head + '<body>' + body);
  server.on('/movies/vars.txt', (_request, response) => response.end('from=swf'));
  await page.goto(server.url('/site/page.html?given=address&other=address'));
}

const variable = (page: Page, name: string) =>
  expect.poll(() => page.evaluate((name) => window.clip.GetVariable?.(name), name));

/** What Prototype 1.6 and MooTools 1.2 do that a script of today stumbles over. */
const OLD_LIBRARIES = `<script>
  Array.from = function (list) { return list.toArray ? list.toArray() : list.length ? [].slice.call(list) : []; };
  Array.prototype.reduce = function () { return this.length > 1 ? this : this[0]; };
  Array.prototype.entries = Array.prototype.toArray = function () { return this.slice(); };
  Array.prototype.toJSON = function () { return '[' + this.join() + ']'; };
  String.prototype.toJSON = function () { return '"' + this + '"'; };
  String.prototype.startsWith = function (text) { return this.indexOf(text) === 0; };
  Object.prototype.toString.call(window.Element);
  window.Element = function (tag) { return document.createElement(tag); };
  window.Node = { ELEMENT_NODE: 1 };
</script>`;

/** Names that pages use for something of their own. */
const OWN_NAMES = `<script>
  for (const name of ['Map', 'Set', 'WeakMap', 'Promise', 'Request', 'Response', 'URL', 'Blob', 'Image', 'Option',
    'JSON', 'Reflect', 'Proxy', 'TextDecoder', 'TextEncoder', 'ResizeObserver', 'MutationObserver', 'CustomEvent']) {
    window[name] = function () { throw new Error("the page's own " + name); };
  }
</script>`;

for (const [what, head] of [
  ['before Reflashed', HEAD + OLD_LIBRARIES + OWN_NAMES + SCRIPT],
  ['after it', HEAD + SCRIPT + OLD_LIBRARIES + OWN_NAMES],
]) {
  test(`plays with the browser's functions replaced ${what}`, async ({ page, server }) => {
    // the page looks itself: what a test runs in it needs Map and Promise
    const look = `<script>
      setInterval(function () {
        const clip = document.getElementById('clip');
        const found = document.getElementsByTagName('embed').length;
        document.title = [found, clip.GetVariable && clip.GetVariable('score')].toString();
      }, 50);
    </script>`;
    await open(page, server, EMBED + look, head);
    await expect(page).toHaveTitle('1,5');
  });
}

test('calls while the page is read reach the first frame', async ({ page, server }) => {
  await open(
    page,
    server,
    `${EMBED}<script>
      const clip = document.getElementById('clip');
      clip.SetVariable('given', 'early');
      window.answer = clip.GetVariable('given');
    </script>`,
  );
  expect(await page.evaluate('answer')).toBe('early');
  await variable(page, 'seen').toBe('early');
  await variable(page, 'given').toBe('early');
});

test("FlashVars win over the address's", async ({ page, server }) => {
  await open(
    page,
    server,
    EMBED.replace('pageapi.swf', 'pageapi.swf?given=address&other=address').replace(
      'width',
      'flashvars="given=vars" width',
    ),
  );
  await variable(page, 'seen').toBe('vars');
  await variable(page, 'other').toBe('address');
});

test('the ways to find the movie', async ({ page, server }) => {
  await open(page, server, EMBED);
  const found = await page.evaluate(() => {
    const clip = document.getElementById('clip');
    const { embeds, plugins } = document;
    const any = document as unknown as Record<string, unknown>;
    return [
      any.clip,
      window.clip,
      embeds.namedItem('clip'),
      (embeds as unknown as Record<string, unknown>).clip,
      embeds[0],
      plugins[0],
      document.getElementsByName('clip')[0],
      document.getElementsByTagName('embed')[0],
      document.body.getElementsByTagName('EMBED')[0],
      document.querySelector('[name=clip]'),
    ].map((element) => element === clip);
  });
  expect(found).toEqual(Array(10).fill(true));
  expect(await page.evaluate(() => [document.embeds.length, 'nobody' in document.embeds])).toEqual([
    1,
    false,
  ]);
});

test("a page's variable of the movie's name stays its own", async ({ page, server }) => {
  await open(page, server, `<script>var clip = 'mine';</script>${EMBED}`);
  expect(await page.evaluate(() => window.clip)).toBe('mine');
});

test("Internet Explorer's <object> around an <embed> has the movie's methods", async ({ page, server }) => {
  await open(
    page,
    server,
    `<object id="outer" classid="clsid:D27CDB6E-AE6D-11cf-96B8-444553540000" width="200" height="100">
      <param name="movie" value="/movies/pageapi.swf">${EMBED}</object>`,
  );
  await expect
    .poll(() =>
      page.evaluate(() => (document.getElementById('outer') as unknown as Methods).GetVariable('score')),
    )
    .toBe('5');
  // one movie, not two
  expect(await page.locator('reflashed-player').count()).toBe(1);
});

test('movies in frames, also in one that a script writes', async ({ page, server }) => {
  server.page('/site/frame.html', EMBED);
  await open(
    page,
    server,
    `<iframe id="ofSite" src="frame.html"></iframe><iframe id="written"></iframe><iframe id="blank" src="about:blank"></iframe><script>
      for (const id of ["written", "blank"]) {
      const inside = document.getElementById(id).contentDocument;
      inside.open();
      inside.write(${JSON.stringify(EMBED)});
      inside.close();
      }
    </script>`,
  );
  for (const id of ['ofSite', 'written', 'blank']) {
    await expect
      .poll(
        () =>
          page.evaluate((id) => {
            const frame = document.getElementById(id) as HTMLIFrameElement;
            const clip = frame.contentDocument!.getElementById('clip') as unknown as Partial<Methods>;
            return clip.GetVariable?.('score');
          }, id),
        { message: id },
      )
      .toBe('5');
  }
});

test('a frame written long after it was empty', async ({ page, server }) => {
  await open(page, server, '<iframe id="late"></iframe>');
  await page.waitForFunction(() => {
    const frame = document.getElementById('late') as HTMLIFrameElement;
    return frame.contentWindow!.Reflashed?.__loaded;
  });
  await page.evaluate((html) => {
    const inside = (document.getElementById('late') as HTMLIFrameElement).contentDocument!;
    inside.write('<p>Loading');
    inside.write(html);
  }, EMBED);
  await expect(page.frameLocator('#late').locator('reflashed-player')).toHaveCount(1);
});

test('an address set later', async ({ page, server }) => {
  await open(
    page,
    server,
    `<script>
      const late = document.createElement('embed');
      late.type = 'application/x-shockwave-flash';
      late.id = late.name = 'clip';
      document.body.append(late);
      setTimeout(() => (document.getElementById('clip').src = '/movies/pageapi.swf'), 100);
    </script>`,
  );
  await variable(page, 'score').toBe('5');
});

test('a script gives the player the keyboard', async ({ page, server }) => {
  await open(page, server, `${EMBED}<input id="other">`);
  await variable(page, 'score').toBe('5');
  const focused = () => page.evaluate(() => document.activeElement?.id);
  await page.locator('#other').focus();
  await page.evaluate(() => document.getElementById('clip')!.focus());
  expect(await focused()).toBe('clip');
});

test('CallFunction, and a callback that throws', async ({ page, server }) => {
  await open(
    page,
    server,
    `<script>eiTest = (value) => value; eiReport = () => {}; eiReady = () => (isReady = true);</script>
    ${EMBED.replace('pageapi', 'eitest')}`,
  );
  await page.waitForFunction('window.isReady');
  const answers = await page.evaluate(() => {
    const clip = document.embeds[0] as unknown as Methods;
    const attempt = (call: () => unknown) => {
      try {
        return call();
      } catch (e) {
        return String(e);
      }
    };
    const request = (name: string, type: string, args = '') =>
      `<invoke name="${name}" returntype="${type}"><arguments>${args}</arguments></invoke>`;
    const two = '<number>2</number><number>3</number>';

    return [
      attempt(() => clip.CallFunction(request('add', 'javascript', two))),
      attempt(() => clip.CallFunction(request('add', 'xml', two))),
      attempt(() => clip.CallFunction(request('nobody', 'javascript'))),
      attempt(() => clip.CallFunction()),
      attempt(() => clip.fail()),
      // and the movie goes on
      attempt(() => clip.add(4, 5)),
    ];
  });
  const error = 'Error: Error calling method on NPObject!';
  expect(answers).toEqual(['5', '<number>5</number>', undefined, error, error, 9]);
});

test('a script that scales the element it looked up before Reflashed was there', async ({ page, server }) => {
  await open(
    page,
    server,
    `${EMBED}<script>
      const early = document.getElementById('clip');
      setTimeout(() => (early.style.transform = 'scale(0.5)'), 1000);
    </script>${SCRIPT}`,
    HEAD,
  );
  const width = () => page.evaluate(() => document.getElementById('clip')!.getBoundingClientRect().width);
  await expect.poll(width).toBe(200);
  await expect.poll(width).toBe(100);
});

test('a movie too small to see starts at once, before those that show', async ({ page, server }) => {
  // 4399.com asks such a movie whether Flash is there, and gives up after 0.6 s
  await open(
    page,
    server,
    `<script>
      const seen = [];
      addEventListener('reflashed-state', ({ target, detail }) => {
        const news = detail.state + ' ' + target.id;
        if (/loading|running/.test(news) && !seen.includes(news)) {
          seen.push(news);
          document.title = seen;
        }
      }, true);
    </script>
    ${EMBED}${EMBED.replaceAll('clip', 'check').replace('width="200" height="100"', 'width="10" height="10"')}`,
  );
  await expect(page).toHaveTitle('loading check,loading clip,running check,running clip');
});

test('a page that covers the movie until it has loaded', async ({ page, server }) => {
  await open(
    page,
    server,
    `<div style="position: relative; width: 200px">${EMBED}
      <div id="cover" style="position: absolute; inset: 0; background: gray"></div></div>
    <script>
      const look = setInterval(() => {
        if (document.getElementById('clip').PercentLoaded() === 100) {
          document.getElementById('cover').remove();
          clearInterval(look);
        }
      }, 50);
    </script>`,
    HEAD.replace("'on'", "'off'") + SCRIPT,
  );
  await page.locator('#clip').click();
  await variable(page, 'score').toBe('5');
});

/** What the content script of Ruffle's extension sends the page when it is about to load. */
const RUFFLE_ARRIVES = `window.postMessage({ to: 'ruffle_page', data: { type: 'load', publicPath: '' } }, '*')`;

test("when Ruffle's extension loads, the page has its own elements again", async ({ page, server }) => {
  await open(
    page,
    server,
    `<object id="outer" name="outer" data="/movies/pageapi.swf" type="application/x-shockwave-flash" width="200"
      height="100"><param name="allowscriptaccess" value="always"><embed id="inner" src="/movies/pageapi.swf"></object>
    ${EMBED}`,
  );
  await variable(page, 'score').toBe('5');
  const before = await page.content();
  expect(before).toContain('<reflashed-player');

  await page.evaluate(RUFFLE_ARRIVES);
  await expect(page.locator('reflashed-player')).toHaveCount(0);
  await expect(page.locator('#outer > param + embed#inner')).toHaveCount(1);
  // by name and by collection, the page's scripts find what they wrote
  expect(await page.evaluate(`window.clip === document.embeds.namedItem('clip') && clip.localName`)).toBe(
    'embed',
  );
  // a Ruffle looks for more in these: its own elements are not among them
  const theirs = `document.body.append(document.createElement('ruffle-object')),
    Object.defineProperty(document.querySelector('ruffle-object'), 'nodeName', { value: 'OBJECT' }),
    [...document.getElementsByTagName('object')].map((el) => el.localName)`;
  expect(await page.evaluate(theirs)).not.toContain('ruffle-object');
  // the page still finds Flash, and Ruffle does not take it for the real one
  expect(await page.evaluate(`navigator.plugins.namedItem('Shockwave Flash').filename`)).toBe('ruffle.js');

  await page.evaluate(
    `document.body.insertAdjacentHTML('beforeend', '<embed id="later" src="/movies/pageapi.swf">')`,
  );
  await page.waitForTimeout(500);
  await expect(page.locator('reflashed-player')).toHaveCount(0);
});

test("where Ruffle's extension is there first, the page is left alone", async ({ page, server }) => {
  const ruffle = '<script>window.RufflePlayer = { sources: { extension: {} } };</script>';
  await open(page, server, EMBED, HEAD + ruffle + SCRIPT);
  await page.waitForTimeout(500);
  await expect(page.locator('reflashed-player')).toHaveCount(0);
  await expect(page.locator('embed#clip')).toHaveCount(1);
});
