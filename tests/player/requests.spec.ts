// URLRequest over nettest.swf: methods, bodies, headers, status, progress, cookies, and a link that posts. The movie
// reports each result to its server.

import type { ServerResponse } from 'node:http';
import { setTimeout as sleep } from 'node:timers/promises';
import { readBody } from '../lib/server';
import { openMovie } from '../lib/stage';
import { expect, test } from '../lib/test';

const MB = 1024 * 1024;

test('nettest.swf', async ({ page, server }) => {
  server.on('/echo', async (request, response) => {
    const { method, url, headers } = request;
    const body = await readBody(request);
    response.end(
      JSON.stringify({
        method,
        url,
        headers,
        body: body.toString('latin1'),
        bodyLen: body.length,
        sum: body.reduce((sum, byte) => sum + byte, 0),
        cookie: headers.cookie ?? '',
      }),
    );
  });
  server.on('/hdrs', (_request, response) => {
    response.writeHead(200, { 'X-Test': 'value1', 'X-Custom': 'abc' }).end('hdrs');
  });
  server.on('/status/404', (_request, response) => {
    response.writeHead(404, { 'X-Test': 'status-404' }).end('status 404 body');
  });
  server.on('/setcookie', (_request, response) => {
    response.writeHead(200, { 'Set-Cookie': 'tc=hello42; Path=/' }).end('cookie set');
  });
  server.on('/big', async (_request, response, url) => {
    const [mb, chunk, delay] = ['mb', 'chunk', 'delay'].map((name) => Number(url.searchParams.get(name)));
    response.writeHead(200, { 'Content-Length': mb * MB });
    for (let sent = 0; sent < mb * MB; sent += chunk) {
      response.write(Buffer.alloc(chunk, 7));
      await sleep(delay);
    }

    response.end();
  });

  await openMovie(page, server, '/movies/nettest.swf');
  await expect
    .poll(() => server.reports.filter((report) => report.startsWith('NETTEST DONE')), { timeout: 45_000 })
    .toHaveLength(1);

  const results = server.reports.filter((report) => /^NETTEST \w+ (PASS|FAIL)/.test(report));
  expect(results.filter((report) => !report.includes(' PASS'))).toEqual([]);
  expect(results).toHaveLength(8);
});

// The movie's first request is left open here; its number is 1.
for (const how of ['the movie closes it', 'the player stops']) {
  test(`a download ends when ${how}`, async ({ page, server }) => {
    let answer: ServerResponse | undefined;
    let isOpen = true;
    server.on('/echo', (_request, response) => {
      // those after it, which the movie makes when this one is closed, stay unanswered
      if (!answer) {
        answer = response;
        response.on('close', () => (isOpen = false));
      }
    });

    await openMovie(page, server, '/movies/nettest.swf');
    await expect.poll(() => !!answer).toBe(true);
    await page.evaluate((stops) => {
      const player = window.player!;
      if (stops) {
        player.stop!();
      } else {
        (player.host!.imports.env as unknown as Record<string, (id: number) => void>).host_http_close(1);
      }
    }, how === 'the player stops');

    // not before its answer has begun: it may be a score on its way. What the browser was asked after that has been
    // done once two requests of ours have gone to the server and back
    for (let i = 0; i < 2; i++) {
      await page.evaluate(async () => (await fetch('report?m=still')).text());
    }

    expect(isOpen).toBe(true);

    answer!.writeHead(200).write('a part of it');
    await expect.poll(() => isOpen).toBe(false);
  });
}
