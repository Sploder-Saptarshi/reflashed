// What a movie may do to its page: getURL and navigateToURL, allowScriptAccess, allowNetworking, pageDomain. The SWF is on
// localhost; the page too, or on 127.0.0.1, another domain. page.swf (tests/movies/src/page.hx) reports what each attempt
// gave. The errors are Flash Player's: #2060 ExternalInterface, #2051 javascript:, #2137 _self, _top and _parent, #2146
// allowNetworking, #2149 fscommand.

import type { BrowserContext, Page } from '@playwright/test';
import { fromRoot } from '../../scripts/paths';
import { chromiumWith } from '../lib/browser';
import { readBody, sendFile, type TestServer } from '../lib/server';
import { waitForTurns } from '../lib/stage';
import { expect, test } from '../lib/test';

test.use({ launchOptions: chromiumWith('--disable-popup-blocking') });

const escapeHtml = (text: string) => text.replace(/&/g, '&amp;').replace(/"/g, '&quot;');

const hostPage = (url: URL) => `<!DOCTYPE html>
<title>page</title>
<script>window.Reflashed = { config: { autoplay: 'on' } };</script>
<script src="/reflashed.js"></script>
<embed type="application/x-shockwave-flash" base="." id="movie" width="300" height="200"
  src="${escapeHtml(url.searchParams.get('src')!)}"
  flashvars="${escapeHtml(url.searchParams.get('flashvars')!)}" ${url.searchParams.get('attributes')}>`;

interface Opened {
  method: string;
  query: string;
  body: string;
}

async function openPage(
  page: Page,
  server: TestServer,
  { otherSite = false, attributes = '', flashvars = '' },
): Promise<Opened[]> {
  const opened: Opened[] = [];
  server.page('/page', hostPage);
  server.on(/^\/opened/, async (request, response) => {
    const body = (await readBody(request)).toString();
    opened.push({ method: request.method!, query: request.url!.slice('/opened'.length), body });
    response.writeHead(200, { 'content-type': 'text/html' }).end('<title>opened</title>');
  });
  server.on('/movies/page.swf', (_request, response) => {
    response.setHeader('access-control-allow-origin', '*');
    return sendFile(response, fromRoot('tests/movies/page.swf'));
  });
  server.on(/\/report$/, (_request, response, url) => {
    server.reports.push(url.searchParams.get('m')!);
    response.setHeader('access-control-allow-origin', '*');
    response.end('ok');
  });

  const query = new URLSearchParams({ src: server.url('/movies/page.swf'), attributes, flashvars });
  await page.goto(server.url(`/page?${query}`, otherSite ? '127.0.0.1' : 'localhost'));
  return opened;
}

const FORBIDDEN = {
  call: '2060',
  callback: '2060',
  fscommand: '2149',
  _self: '2137',
  _top: '2137',
  javascript: '2051',
};

const INTERNAL = {
  available: 'false',
  call: '2067',
  callback: '2067',
  _blank: '2146',
  _self: '2146',
  _top: '2146',
  other: '2146',
  javascript: '2146',
  fscommand: '2149',
};

for (const { name, otherSite = false, attributes = '', differs } of [
  { name: 'same site', differs: {} },
  { name: 'same site, never', attributes: 'allowscriptaccess=never', differs: FORBIDDEN },
  { name: 'other site', otherSite: true, differs: FORBIDDEN },
  {
    name: 'other site, sameDomain',
    otherSite: true,
    attributes: 'allowscriptaccess=sameDomain',
    differs: FORBIDDEN,
  },
  { name: 'other site, always', otherSite: true, attributes: 'allowscriptaccess=always', differs: {} },
  {
    name: 'allowNetworking=internal',
    attributes: 'allownetworking=internal allowscriptaccess=always',
    differs: INTERNAL,
  },
]) {
  test(`rules: ${name}`, async ({ page, server }) => {
    await openPage(page, server, { otherSite, attributes });
    await expect.poll(() => server.reports.length, { timeout: 45_000 }).toBeGreaterThan(0);

    const results = server.reports[0].split(';').filter(Boolean);
    expect(Object.fromEntries(results.map((result) => result.split(/=(.*)/s).slice(0, 2)))).toEqual({
      available: 'true',
      call: '3',
      callback: 'ok',
      pageDomain: server.url('/', otherSite ? '127.0.0.1' : 'localhost'),
      sandbox: 'remote',
      _blank: 'ok',
      _self: 'ok',
      _top: 'ok',
      other: 'ok',
      javascript: 'ok',
      fscommand: 'ok',
      ...differs,
    });
  });
}

/** `go`: "<window>|<address>[|<POST data>]". */
async function follow(page: Page, server: TestServer, go: string): Promise<Opened[]> {
  const opened = await openPage(page, server, { flashvars: `go=${encodeURIComponent(go)}` });
  await expect.poll(() => opened.length, { timeout: 45_000 }).toBeGreaterThan(0);
  return opened;
}

async function expectPages(page: Page, context: BrowserContext, count: number, title: string) {
  await expect.poll(() => context.pages().length).toBe(count);
  await expect(page).toHaveTitle(title);
}

test('link: _blank', async ({ page, context, server }) => {
  const opened = await follow(page, server, '_blank|/opened/a%20b?q=%2D2&x=1');
  expect(opened).toEqual([{ method: 'GET', query: '/a%20b?q=%2D2&x=1', body: '' }]);
  await expectPages(page, context, 2, 'page');
});

test('link: _self', async ({ page, context, server }) => {
  const opened = await follow(page, server, '_self|/opened?y=1');
  expect(opened).toEqual([{ method: 'GET', query: '?y=1', body: '' }]);
  await expectPages(page, context, 1, 'opened');
});

test('link: without a window, a new one', async ({ page, context, server }) => {
  const opened = await follow(page, server, '|/opened');
  expect(opened).toEqual([{ method: 'GET', query: '', body: '' }]);
  await expectPages(page, context, 2, 'page');
});

test('link: POST', async ({ page, context, server }) => {
  const opened = await follow(page, server, '_blank|/opened|a=1%262&b=x+y');
  expect(opened).toEqual([{ method: 'POST', query: '', body: 'b=x+y&a=1%262' }]);
  await expectPages(page, context, 2, 'page');
});

for (const [name, otherSite, expected] of [
  ['runs on the page', false, 42],
  ['not from another site', true, null],
] as const) {
  test(`javascript: ${name}`, async ({ page, server }) => {
    const flashvars = `go=${encodeURIComponent('_self|javascript:void(window.fromMovie=42)')}`;
    await openPage(page, server, { otherSite, flashvars });
    await expect.poll(() => server.reports.length, { timeout: 45_000 }).toBeGreaterThan(0);
    // the movie reports before it asks for the address, and the browser runs a javascript: address as a task of its own
    await waitForTurns(page);
    const fromMovie = () => page.evaluate(() => (window as { fromMovie?: number }).fromMovie ?? null);
    await expect.poll(fromMovie).toBe(expected);
  });
}
