// HTTP over fetch(). A request runs by itself; the player (apple/Foundation/URLLoad.m) asks for its state, headers and
// bytes.

import { finalAddress } from '../../../common/final-address';
import { encodeText } from '../../../common/wasm-memory';
import { errorMessage, type HostContext, type HostImports } from '../context';
import { ByteQueue } from './byte-queue';

const State = { Waiting: 0, HasHeaders: 1, Done: 2, Failed: 3 } as const;

// NSURLError codes
const CANNOT_FIND_HOST = -1003;
const CANNOT_CONNECT = -1004;
const CONNECTION_LOST = -1005;

interface Exchange {
  state: number;
  status: number;
  url: string;
  headers: string;
  body: ByteQueue;
  /** Content-Length; -1: not said. */
  length: number;
  error: number;
  isClosed: boolean;
  /** Of the answer's body, once it comes. */
  reader?: ReadableStreamDefaultReader<Uint8Array>;
}

/** Headers for fetch() from "Name: value" lines. X-FW- ones are the player's notes to us. */
function parseHeaders(text: string): Record<string, string> {
  const headers: Record<string, string> = {};
  for (const line of text.split('\n')) {
    const colon = line.indexOf(':');
    if (colon > 0 && !/^x-fw-/i.test(line)) {
      headers[line.slice(0, colon)] = line.slice(colon + 1).trim();
    }
  }

  return headers;
}

function errorCode(e: unknown): number {
  const code = String((e as { cause?: { code?: string } }).cause?.code ?? '');
  if (/ENOTFOUND|EAI_AGAIN/.test(code)) {
    return CANNOT_FIND_HOST;
  }

  return /ECONNREFUSED/.test(code) ? CANNOT_CONNECT : CONNECTION_LOST;
}

export function createHttp({ memory, options, logVerbose }: HostContext) {
  const exchanges = new Map<number, Exchange>();
  let lastId = 0;

  /**
   * As the plug-in's requests went: with cookies, unless the player says not to. A server that lets any page read its
   * files (Access-Control-Allow-Origin: *) does so only without them, hence the second try.
   */
  const request = async (url: string, init: RequestInit, isCrossSite: boolean): Promise<Response> => {
    const fetchIt = options.fetch ?? fetch;
    try {
      return await fetchIt(url, init);
    } catch (e) {
      const canRetry =
        !options.fetch && isCrossSite && /^(GET|HEAD)$/.test(init.method!) && init.credentials !== 'omit';
      if (!canRetry) {
        throw e;
      }

      return fetchIt(url, { ...init, credentials: 'omit' });
    }
  };

  /**
   * Stops the download of an answer. A request without one yet is left to go on until it has one: the server may not
   * have it yet, and a movie sends a score and closes. Its answer is then not read.
   */
  const close = (exchange: Exchange) => {
    exchange.isClosed = true;
    exchange.reader?.cancel().catch(() => {}); // it has failed already
  };

  const run = async (exchange: Exchange, init: RequestInit & { headers: Record<string, string> }) => {
    const url = options.rewriteUrl ? options.rewriteUrl(exchange.url) : exchange.url;
    const isCrossSite = new URL(url, location.href).origin !== location.origin;

    // The browser sends its own User-Agent, as for the plug-in. A header of the player's own would make it ask another
    // site first (a CORS preflight), which a server that only says "Access-Control-Allow-Origin: *" does not answer.
    for (const name of Object.keys(init.headers)) {
      if (/^user-agent$/i.test(name) || (isCrossSite && /^x-flash-version$/i.test(name))) {
        delete init.headers[name];
      }
    }

    const response = await request(url, init, isCrossSite);
    if (exchange.isClosed) {
      await response.body?.cancel();
      return;
    }

    exchange.status = response.status;
    exchange.url = finalAddress(exchange.url, url, response.url);
    exchange.headers = [...response.headers].map(([name, value]) => `${name}: ${value}`).join('\n');
    exchange.length = Number(response.headers.get('content-length') ?? -1);
    exchange.state = State.HasHeaders;

    const reader = response.body?.getReader();
    exchange.reader = reader;
    for (let part = await reader?.read(); part && !part.done; part = await reader!.read()) {
      exchange.body.push(part.value);
    }

    exchange.state = State.Done;
  };

  const imports: HostImports = {
    host_http_start: (
      methodAt: number,
      urlAt: number,
      headersAt: number,
      bodyAt: number,
      bodyLength: number,
    ) => {
      const id = ++lastId;
      const method = memory.string(methodAt);
      const headers = memory.string(headersAt);
      const hasBody = bodyLength && method !== 'GET' && method !== 'HEAD';

      const exchange: Exchange = {
        state: State.Waiting,
        status: 0,
        url: options.replaceUrl?.(memory.string(urlAt)) ?? memory.string(urlAt),
        headers: '',
        body: new ByteQueue(),
        length: -1,
        error: 0,
        isClosed: false,
      };

      exchanges.set(id, exchange);
      logVerbose(`[http] ${method} ${exchange.url}`);

      run(exchange, {
        method,
        headers: parseHeaders(headers),
        redirect: 'follow',
        credentials: /^x-fw-no-cookies:/im.test(headers) ? 'omit' : 'include',
        body: hasBody ? memory.copy(bodyAt, bodyLength) : undefined,
      }).catch((e) => {
        exchange.state = State.Failed;
        exchange.error = errorCode(e);
        logVerbose(`[http] failed ${exchange.url} ${errorMessage(e)}`);
      });
      return id;
    },

    host_http_state: (id: number) => exchanges.get(id)?.state ?? State.Failed,
    host_http_status: (id: number) => exchanges.get(id)?.status ?? 0,
    host_http_error: (id: number) => exchanges.get(id)?.error || CONNECTION_LOST,
    host_http_length: (id: number) => exchanges.get(id)?.length ?? -1,

    // the final address or the headers; without a buffer only the length
    host_http_text: (id: number, wantsHeaders: number, at: number, size: number) => {
      const exchange = exchanges.get(id);
      const text = (wantsHeaders ? exchange?.headers : exchange?.url) ?? '';
      if (at) {
        memory.writeString(at, size, text);
      }

      return encodeText(text).length;
    },

    // without a buffer: how much there is
    host_http_read: (id: number, at: number, size: number) => {
      const body = exchanges.get(id)?.body;
      if (!body) {
        return 0;
      }

      return at ? body.moveTo(memory, at, size) : body.length;
    },

    host_http_close: (id: number) => {
      const exchange = exchanges.get(id);
      if (exchange) {
        close(exchange);
      }

      exchanges.delete(id);
    },
  };

  return {
    imports,
    close: () => {
      exchanges.forEach(close);
      exchanges.clear();
    },
  };
}
