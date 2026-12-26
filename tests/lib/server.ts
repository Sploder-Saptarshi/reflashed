// The web server of the tests. It has the player as a site would (/reflashed.js, /js, /assets), the folders of
// tests/ with movies and pages, and what a test adds.

import { createReadStream } from 'node:fs';
import { stat } from 'node:fs/promises';
import http, { type IncomingMessage, type ServerResponse } from 'node:http';
import type { AddressInfo } from 'node:net';
import path from 'node:path';
import { fromRoot, IS_ISOLATED, PLAYER_WASM, PLAYER_WASM_MT, PLAYER_WASM_NT, WEB } from '../../scripts/paths';

export type Handler = (request: IncomingMessage, response: ServerResponse, url: URL) => unknown;

const TYPES: Record<string, string> = {
  '.css': 'text/css',
  '.html': 'text/html',
  '.jpg': 'image/jpeg',
  '.js': 'text/javascript',
  '.json': 'application/json',
  '.png': 'image/png',
  '.svg': 'image/svg+xml',
  '.webp': 'image/webp',
  '.swf': 'application/x-shockwave-flash',
  '.ttf': 'font/ttf',
  '.txt': 'text/plain',
  '.wasm': 'application/wasm',
  '.xml': 'text/xml',
};

export const typeOf = (file: string) => TYPES[path.extname(file)] ?? 'application/octet-stream';

/** Folders by the start of their address; the first that fits counts. */
type Folders = [prefix: string, folder: string][];

const FOLDERS: Folders = [
  ['/movies/', fromRoot('tests/movies')],
  ['/', WEB],
];

const PLAYERS: Record<string, string> = {
  '/assets/reflashed.wasm': PLAYER_WASM,
  '/assets/reflashed_nt.wasm': PLAYER_WASM_NT,
  '/assets/reflashed_mt.wasm': PLAYER_WASM_MT,
};

export async function readBody(request: IncomingMessage): Promise<Buffer> {
  const chunks: Buffer[] = [];
  for await (const chunk of request) {
    chunks.push(chunk as Buffer);
  }

  return Buffer.concat(chunks);
}

export async function sendFile(response: ServerResponse, file: string): Promise<void> {
  const found = await stat(file).catch(() => null);
  if (!found?.isFile()) {
    response.writeHead(404).end();
    return;
  }

  response.writeHead(200, { 'content-type': typeOf(file), 'content-length': found.size });
  createReadStream(file).pipe(response);
}

export class TestServer {
  /** What movies reported by loading report?m=<text>. */
  readonly reports: string[] = [];
  /** Its pages may share memory with their workers. */
  isolated = IS_ISOLATED;
  private readonly routes: { path: string | RegExp; handler: Handler }[] = [];
  private readonly folders: Folders = [...FOLDERS];
  private readonly http = http.createServer((request, response) => {
    if (this.isolated) {
      response.setHeader('cross-origin-opener-policy', 'same-origin');
      response.setHeader('cross-origin-embedder-policy', 'require-corp');
      response.setHeader('cross-origin-resource-policy', 'cross-origin');
    }

    Promise.resolve(this.answer(request, response)).catch((e: Error) => {
      console.error(`${request.url}: ${e.message}`);
      response.destroy();
    });
  });

  async start(port = 0): Promise<this> {
    await new Promise<void>((done) => this.http.listen(port, done));
    return this;
  }

  async stop(): Promise<void> {
    this.http.closeAllConnections();
    await new Promise((done) => this.http.close(done));
  }

  get port(): number {
    return (this.http.address() as AddressInfo).port;
  }

  /** An address on this server. */
  url(address = '/', host = 'localhost'): string {
    return new URL(address, `http://${host}:${this.port}/`).href;
  }

  on(address: string | RegExp, handler: Handler): this {
    this.routes.push({ path: address, handler });
    return this;
  }

  page(address: string, html: string | ((url: URL) => string), headers: Record<string, string> = {}): this {
    return this.on(address, (_request, response, url) => {
      response.writeHead(200, { 'content-type': 'text/html', ...headers });
      response.end(typeof html === 'string' ? html : html(url));
    });
  }

  file(address: string | RegExp, file: string): this {
    return this.on(address, (_request, response) => sendFile(response, file));
  }

  folder(prefix: string, folder: string): this {
    this.folders.unshift([prefix, folder]);
    return this;
  }

  private answer(request: IncomingMessage, response: ServerResponse): unknown {
    const url = new URL(request.url!, `http://${request.headers.host}`);
    const address = decodeURIComponent(url.pathname);

    const route = this.routes.find(({ path: wanted }) =>
      typeof wanted === 'string' ? wanted === address : wanted.test(address),
    );
    if (route) {
      return route.handler(request, response, url);
    }

    if (address.endsWith('/report')) {
      this.reports.push(url.searchParams.get('m') ?? '');
      return response.end('ok');
    }

    if (address in PLAYERS) {
      return sendFile(response, PLAYERS[address]);
    }

    const [prefix, folder] = this.folders.find(([start]) => address.startsWith(start))!;
    return sendFile(response, path.join(folder, path.normalize(`/${address.slice(prefix.length)}`)));
  }
}
