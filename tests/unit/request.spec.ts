// Where a movie's request goes and how its answer is read (src/element/movie/request.ts, docs/API.md).

import { expect, test } from '@playwright/test';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { fakePage } from './lib/page';

fakePage('https://www.site.com/page.html');

const load = () => import('../../src/element/movie/request');
const player = (options: Record<string, unknown>) =>
  ({ option: (name: string) => options[name] }) as unknown as ReflashedPlayer;

async function rewritten(url: string, options: Record<string, unknown> = {}): Promise<string> {
  const { rewriteAddress } = await load();
  return rewriteAddress(player(options), url);
}

test('urlRewrites: the first rule that matches, by text or by pattern', async () => {
  const urlRewrites = [
    ['http://old.example/', '/files/'],
    [/\?v=\d+/, ''],
    ['old.example', 'never.example'],
  ];
  expect(await rewritten('http://old.example/a.swf?v=2', { urlRewrites })).toBe('/files/a.swf?v=2');
  expect(await rewritten('https://b.com/a.swf?v=2', { urlRewrites })).toBe('https://b.com/a.swf');
  expect(await rewritten('https://b.com/a.swf', { urlRewrites })).toBe('https://b.com/a.swf');
});

test('urlRewrites as a function, which may leave an address as it is', async () => {
  const urlRewrites = (url: string) => (url.endsWith('.swf') ? '/local.swf' : null);
  expect(await rewritten('https://b.com/a.swf', { urlRewrites })).toBe('/local.swf');
  expect(await rewritten('https://b.com/a.xml', { urlRewrites })).toBe('https://b.com/a.xml');
});

test('http: becomes https: on an https: page', async () => {
  expect(await rewritten('http://a.com/x?u=http://b.com')).toBe('https://a.com/x?u=http://b.com');
  expect(await rewritten('HTTP://a.com/x')).toBe('https://a.com/x');
  // what a rewrite gives, too
  expect(await rewritten('/x', { urlRewrites: [['/x', 'http://a.com/y']] })).toBe('https://a.com/y');
  expect(await rewritten('http://localhost.evil.com/')).toBe('https://localhost.evil.com/');

  for (const url of ['http://localhost:8080/a', 'http://127.0.0.1/a', 'http://[::1]:80/a', 'ftp://a.com/']) {
    expect(await rewritten(url)).toBe(url);
  }

  expect(await rewritten('http://a.com/', { upgradeToHttps: false })).toBe('http://a.com/');
});

test('an http: page keeps http: addresses', async () => {
  Object.assign(globalThis, { location: new URL('http://www.site.com/') });
  expect(await rewritten('http://a.com/x')).toBe('http://a.com/x');
});

test("a movie's file name is one the player's file system can hold", async () => {
  const { movieName } = await load();
  const nameOf = (url: string) => movieName(new URL(url, 'https://a.com/'));
  expect(nameOf('/games/My%20Game (1).swf?id=2')).toBe('My_20Game_20_1_.swf');
  expect(nameOf('/play.php?game=1')).toBe('play.php.swf');
  expect(nameOf('/Intro.SWF')).toBe('Intro.SWF');
  expect(nameOf('/')).toBe('movie.swf');
});

// a server's content-length may be of the compressed file, or wrong
test('reads the whole answer whatever length the server says', async () => {
  const { readBody } = await load();
  const chunks = [new Uint8Array(70_000).fill(1), new Uint8Array(3).fill(2), new Uint8Array(100_000).fill(3)];
  const whole = Buffer.concat(chunks);

  const cases: Record<string, string>[] = [
    {},
    { 'content-length': String(whole.length) },
    { 'content-length': '10' },
    { 'content-length': '999999' },
    { 'content-length': '10', 'content-encoding': 'gzip' },
  ];
  for (const headers of cases) {
    const body = new ReadableStream({
      start(controller) {
        chunks.forEach((chunk) => controller.enqueue(chunk));
        controller.close();
      },
    });
    const progress = { loaded: 0, total: 0, done: false, startedAt: 0 };
    const bytes = await readBody(new Response(body, { headers }), progress, () => {});

    expect(Buffer.from(bytes).equals(whole), JSON.stringify(headers)).toBe(true);
    expect(progress.loaded).toBe(whole.length);
    // the length of a compressed answer says nothing about the file's
    expect(progress.total).toBe(headers['content-encoding'] ? 0 : Number(headers['content-length'] ?? 0));
  }
});
