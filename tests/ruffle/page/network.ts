// The network as Ruffle's tests have it (its tests/framework/src/backends/navigator.rs): addresses with "?debug-…"
// answer by themselves, http://host/x is the test's own file host/x, and with log_fetch each request is part of the
// output.

import type { SocketEvent, TraceJob } from '../protocol';
import { sleep } from './sleep';

export const realFetch = window.fetch;

const HELLO = 'Hello, World!';
const POLICY_PORT = 843;
const POLICY =
  '<?xml version="1.0"?><cross-domain-policy><allow-access-from domain="*" to-ports="*"/></cross-domain-policy>\0';

/** Headers that every request has; the log leaves them out. */
const USUAL_HEADERS =
  /^(content-type|content-length|user-agent|referer|accept.*|x-flash-version|cache-control|connection|host)$/i;

const folderOf = (address: string) => address.replace(/[^/]*$/, '');

/** An error as the player's host reads it from a failed fetch (src/player/host/network/http.ts). */
const networkError = (message: string, code: string) =>
  Object.assign(new TypeError(message), { cause: { code } });

type HeaderList = Record<string, string>;

function bodyInLog(body: Uint8Array, type: string): string {
  const text = new TextDecoder().decode(body);
  if (type === 'application/x-www-form-urlencoded') {
    return text;
  }

  if (type.startsWith('multipart/form-data')) {
    return text.replace(/\r/g, '\\r');
  }

  return `[${[...body].map((byte) => byte.toString(16).toUpperCase().padStart(2, '0')).join(', ')}]`;
}

function logRequest(address: string, init: RequestInit, output: string[]): void {
  const headers = (init.headers ?? {}) as HeaderList;
  output.push('Navigator::fetch:', `  URL: ${address}`, `  Method: ${init.method || 'GET'}`);

  const unusual = Object.entries(headers).filter(([name]) => !USUAL_HEADERS.test(name));
  if (unusual.length) {
    output.push('  Headers:', ...unusual.map(([name, value]) => `${name}: ${value}`));
  }

  if (init.body) {
    const type = headers['Content-Type'] || headers['Content-type'] || '';
    output.push(`  Mime-Type: ${type}`, `  Body: ${bodyInLog(init.body as Uint8Array, type)}`);
  }
}

/** The file in pieces, as "debug-…" in its address says: in chunks, broken off, without a length. */
function inPieces(bytes: Uint8Array<ArrayBuffer>, query: URLSearchParams): Response {
  const chunk = Number(query.get('debug-chunk-size')) || bytes.length || 1;
  const end = Math.min(bytes.length, Number(query.get('debug-chunk-error-after') ?? bytes.length));
  let sent = 0;

  const stream = new ReadableStream({
    async pull(controller) {
      if (sent >= end) {
        if (end < bytes.length) {
          controller.error(new TypeError('broke off'));
        } else {
          controller.close();
        }

        return;
      }

      if (sent) {
        await sleep(20);
      }

      const next = Math.min(end, sent + chunk);
      controller.enqueue(bytes.slice(sent, next));
      sent = next;
    },
  });

  const headers = query.has('debug-no-content-length')
    ? undefined
    : { 'content-length': String(bytes.length) };
  return new Response(stream, { headers });
}

/** The answer to an address with "?debug-…", or null. */
function debugAnswer({ search, searchParams }: URL): Response | null {
  if (search.startsWith('?debug-success')) {
    const text = search.startsWith('?debug-success-empty') ? '' : HELLO;
    return new Response(text, { headers: { 'content-length': String(text.length) } });
  }

  if (search.startsWith('?debug-error-statuscode')) {
    return new Response('', { status: Number(searchParams.get('debug-error-statuscode')) || 500 });
  }

  if (search.startsWith('?debug-error-dns')) {
    throw networkError('no such host', 'ENOTFOUND');
  }

  return null;
}

/** window.fetch for one test. */
export function createFetch(job: TraceJob, output: string[]): typeof fetch {
  const folder = folderOf(job.url);

  return async (input, init = {}) => {
    const address = input as string;
    const isFile = address.startsWith('file:');
    const local = address.replace(/^file:\/\/\/?(?:Z\|\/)?/i, new URL(folder, location.href).href);
    const url = new URL(local, location.href);
    const isOwn = url.origin === location.origin;

    if (job.fetchLog) {
      logRequest(address.replace(`${location.origin}/${folder}`, 'file:///'), init, output);
    }

    const comingFrom = (response: Response) =>
      Object.defineProperty(response, 'url', { value: isFile ? address : url.href });

    const answer = debugAnswer(url);
    if (answer) {
      return comingFrom(answer);
    }

    if (job.proxy && url.port && !isOwn) {
      return realFetch(url.href, init);
    }

    const response = await realFetch(isOwn ? url.href : folder + url.hostname + url.pathname);
    if (isOwn && !url.search.includes('debug-')) {
      return isFile && response.ok ? comingFrom(response) : response;
    }

    if (!response.ok) {
      throw networkError('not there', 'ECONNREFUSED');
    }

    return comingFrom(inPieces(new Uint8Array(await response.arrayBuffer()), url.searchParams));
  };
}

/** A synchronous read of a file beside the movie. */
export function readBeside(relativeUrl: string, job: TraceJob): Uint8Array | null {
  const movie = new URL(job.url, location.href);
  const request = new XMLHttpRequest();
  request.open('GET', new URL(relativeUrl.replace(/^file:\/+/, ''), movie).href, false);
  request.overrideMimeType('text/plain; charset=x-user-defined');
  request.send();

  return request.status === 200
    ? Uint8Array.from(request.responseText, (character) => character.charCodeAt(0) & 0xff)
    : null;
}

/** The server of a test's socket.json, as far as the player uses a WebSocket. It also answers the policy request. */
class ScriptedSocket {
  readyState: number = WebSocket.CONNECTING;
  onopen?: () => void;
  onclose?: () => void;
  onmessage?: (event: { data: string | ArrayBuffer }) => void;

  private next = 0;
  private isOver = false;
  private readonly received: number[] = [];

  constructor(
    private readonly events: SocketEvent[],
    private readonly port: number,
  ) {
    setTimeout(() => {
      this.readyState = WebSocket.OPEN;
      this.onopen?.();
      if (port !== POLICY_PORT) {
        this.goOn();
      }
    });
  }

  close(): void {
    this.isOver = true;
  }

  send(bytes: Uint8Array): void {
    if (this.port === POLICY_PORT) {
      this.onmessage?.({ data: POLICY });
      setTimeout(() => this.onclose?.());
      return;
    }

    this.received.push(...bytes);
    this.goOn();
  }

  /** The server's part, until it waits for the movie. */
  private goOn(): void {
    for (; !this.isOver && this.next < this.events.length; this.next++) {
      const { type, payload, expected } = this.events[this.next];

      if (type === 'Disconnect') {
        this.isOver = true;
        this.onclose?.();
      } else if (type === 'Send') {
        this.onmessage?.({ data: new Uint8Array(payload!).buffer });
      } else if (type === 'Receive') {
        if (this.received.length < expected!.length) {
          return;
        }

        const got = this.received.splice(0, expected!.length);
        if (got.join() !== expected!.join()) {
          console.log(`[socket] expected ${expected}, got ${got}`);
        }
      } else {
        return;
      }
    }
  }
}

export const createSocketServer =
  (events: SocketEvent[], log: string[] | null) =>
  (host: string, port: number): WebSocket => {
    if (port !== POLICY_PORT) {
      log?.push('Navigator::connect_socket', `    Host: ${host}; Port: ${port}`);
    }

    return new ScriptedSocket(events, port) as unknown as WebSocket;
  };
