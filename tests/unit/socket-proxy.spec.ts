// scripts/socket-proxy.ts, which gives pages TCP connections and so must give only those that --allow and --origin
// name. The other end is an echo server of the test's own.

import { once } from 'node:events';
import type { Server } from 'node:http';
import net, { type AddressInfo } from 'node:net';
import { expect, test } from '@playwright/test';
import { WebSocket } from 'ws';
import { isAllowed, parseOptions, serve } from '../../scripts/socket-proxy';

let echo: net.Server;
let port: number;
const proxies: Server[] = [];
const sockets: WebSocket[] = [];

test.beforeEach(async () => {
  echo = net.createServer((socket) => {
    socket.on('error', () => {});
    // "bye" hangs up
    socket.on('data', (data) => (data.toString() === 'bye' ? socket.end() : socket.write(data)));
  });
  await once(echo.listen(0, '127.0.0.1'), 'listening');
  port = (echo.address() as AddressInfo).port;
});

test.afterEach(() => {
  sockets.splice(0).forEach((socket) => socket.terminate());
  proxies.splice(0).forEach((proxy) => proxy.close());
  echo.close();
});

async function proxy(...args: string[]): Promise<string> {
  const server = await serve(parseOptions(['--listen', '0', '--quiet', ...args]));
  proxies.push(server);
  return `ws://127.0.0.1:${(server.address() as AddressInfo).port}`;
}

/** The open WebSocket, or the HTTP status that refused it. */
function open(address: string, origin?: string): Promise<WebSocket | number> {
  const socket = new WebSocket(address, 'binary', { origin });
  sockets.push(socket);
  return new Promise((resolve, reject) => {
    socket.on('open', () => resolve(socket));
    socket.on('unexpected-response', (_request, response) => resolve(response.statusCode!));
    socket.on('error', reject);
  });
}

test('passes bytes both ways, and the end of the connection', async () => {
  const address = await proxy('--allow', `127.0.0.1:${port}`);
  const socket = (await open(`${address}/127.0.0.1/${port}`)) as WebSocket;

  const sent = Buffer.from(Array.from({ length: 100_000 }, (_, i) => i & 255));
  const received: Buffer[] = [];
  socket.on('message', (data: Buffer) => received.push(data));
  socket.send(sent);
  await expect.poll(() => Buffer.concat(received).length).toBe(sent.length);
  expect(Buffer.concat(received).equals(sent)).toBe(true);

  const closed = once(socket, 'close');
  socket.send(Buffer.from('bye'));
  expect((await closed)[0]).toBe(1000);
});

test('refuses what is not allowed, without connecting', async () => {
  let connections = 0;
  echo.on('connection', () => connections++);
  const address = await proxy('--allow', `127.0.0.1:1`, '--allow', `other.example:${port}`);

  expect(await open(`${address}/127.0.0.1/${port}`)).toBe(403);
  expect(await open(`${address}/nothing`)).toBe(400);
  // allowed, but nothing listens there
  expect(await open(`${address}/127.0.0.1/1`)).toBe(502);
  expect(connections).toBe(0);
});

test('--origin: only those sites', async () => {
  const address = await proxy('--allow', `127.0.0.1:${port}`, '--origin', 'https://site.com');
  const target = `${address}/127.0.0.1/${port}`;
  expect(await open(target)).toBe(403);
  expect(await open(target, 'https://site.com.evil.net')).toBe(403);
  expect(await open(target, 'https://site.com')).toBeInstanceOf(WebSocket);
});

test('--max: so many at a time, and a closed one makes room', async () => {
  const address = await proxy('--allow', `127.0.0.1:${port}`, '--max', '1');
  const target = `${address}/127.0.0.1/${port}`;
  const first = (await open(target)) as WebSocket;
  expect(await open(target)).toBe(503);

  first.close();
  await expect.poll(async () => typeof (await open(target))).toBe('object');
});

test('which hosts and ports --allow names', () => {
  const allows = (patterns: string[], host: string, at: number) => {
    const { allow } = parseOptions(patterns.flatMap((pattern) => ['--allow', pattern]));
    return isAllowed({ host, port: at, secure: false }, allow);
  };

  expect(allows(['Game.Example.com:843,9000-9002'], 'game.example.com', 9001)).toBe(true);
  expect(allows(['game.example.com:843,9000-9002'], 'game.example.com', 843)).toBe(true);
  expect(allows(['game.example.com:843,9000-9002'], 'game.example.com', 9003)).toBe(false);
  expect(allows(['game.example.com:843,9000-9002'], 'game.example.com', 84)).toBe(false);
  expect(allows(['*.example.com:*'], 'a.b.example.com', 1)).toBe(true);
  expect(allows(['*.example.com:*'], 'evilexample.com', 1)).toBe(false);
  expect(allows(['*.example.com:*'], 'example.com', 1)).toBe(false);
  expect(allows(['*.example.com:*'], 'example.com.evil.net', 1)).toBe(false);
  expect(allows([], 'localhost', 80)).toBe(false);
  expect(() => parseOptions(['--allow', 'no-port.example'])).toThrow();
});
