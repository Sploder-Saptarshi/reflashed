// WebSocket -> TCP proxy for Flash sockets (Socket, XMLSocket, SecureSocket, RTMP): a page cannot open TCP connections, so
// the player opens a WebSocket here and this passes the bytes on.
//
//   npm run socket-proxy -- --allow game.example.com:9339,843 [--allow '*.example.com:*'] [--origin https://site]
//                           [--listen 8181] [--host 127.0.0.1] [--max 256] [--quiet]
//
// Then give the element the option socketProxy: 'ws://127.0.0.1:8181/{host}/{port}?tls={tls}' (docs/API.md). Only what
// --allow names can be reached (host:port[,port or from-to...]; * for any), else anyone could use the proxy to look around
// your network. --origin, repeatable, limits which sites may use it. websockify works too, for one server each:
// socketProxy: [{ host, port, proxyUrl: 'ws://...' }].

import { createServer, type IncomingMessage, type Server } from 'node:http';
import net from 'node:net';
import type { Duplex } from 'node:stream';
import tls from 'node:tls';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { type WebSocket, WebSocketServer } from 'ws';

export interface ProxyOptions {
  listen: number;
  host: string;
  allow: AllowedAddress[];
  /** Sites that may use it; none: all. */
  origins: string[];
  /** Connections at a time. */
  max: number;
  quiet: boolean;
}

interface AllowedAddress {
  host: string;
  ports: string[];
}

interface Target {
  host: string;
  port: number;
  secure: boolean;
}

const CONNECT_TIMEOUT_MS = 15_000;
const MAX_MESSAGE = 1 << 26;
const NORMAL_CLOSE = 1000;

export function parseOptions(args: string[]): ProxyOptions {
  const { values } = parseArgs({
    args,
    options: {
      listen: { type: 'string', default: '8181' },
      host: { type: 'string', default: '127.0.0.1' },
      allow: { type: 'string', multiple: true, default: [] },
      origin: { type: 'string', multiple: true, default: [] },
      max: { type: 'string', default: '256' },
      quiet: { type: 'boolean', default: false },
    },
  });

  return {
    listen: Number(values.listen),
    host: values.host,
    allow: values.allow.map(parseAddress),
    origins: values.origin,
    max: Number(values.max),
    quiet: values.quiet,
  };
}

function parseAddress(text: string): AllowedAddress {
  const [, host, ports] = /^(.+):([\d,*-]+)$/.exec(text) ?? [];
  if (!host) {
    throw new Error('--allow host:port');
  }

  return { host: host.toLowerCase(), ports: ports.split(',') };
}

export function isAllowed({ host, port }: Target, allowed: AllowedAddress[]): boolean {
  const matchesHost = (pattern: string) =>
    pattern === '*' || pattern === host || (pattern.startsWith('*.') && host.endsWith(pattern.slice(1)));

  const matchesPort = (range: string) => {
    const [from, to = from] = range.split('-');
    return range === '*' || (port >= Number(from) && port <= Number(to));
  };

  return allowed.some((address) => matchesHost(address.host) && address.ports.some(matchesPort));
}

/** /host/port?tls=1 */
function parseTarget(address = ''): Target | null {
  try {
    const url = new URL(address, 'http://proxy');
    const [, host, port] = /\/([^/]+)\/(\d+)\/?$/.exec(url.pathname)!;
    return {
      host: decodeURIComponent(host).toLowerCase(),
      port: Number(port),
      secure: url.searchParams.get('tls') === '1',
    };
  } catch {
    return null;
  }
}

function connect({ host, port, secure }: Target, onConnect: () => void): net.Socket {
  const socket = secure
    ? tls.connect({ host, port, servername: net.isIP(host) ? undefined : host }, onConnect)
    : net.connect({ host, port }, onConnect);

  return socket.setNoDelay(true);
}

/** Passes the bytes on both ways; a side that cannot keep up stops the other. */
function join(web: WebSocket, tcp: net.Socket, incoming: Duplex): void {
  tcp.on('data', (data) => {
    web.send(data);
    if (incoming.writableNeedDrain) {
      tcp.pause();
      incoming.once('drain', () => tcp.resume());
    }
  });
  web.on('message', (data: Buffer) => {
    if (data.length && !tcp.write(data)) {
      web.pause();
      tcp.once('drain', () => web.resume());
    }
  });
  tcp.on('close', () => web.close(NORMAL_CLOSE));
  web.on('close', () => tcp.destroy());
  web.on('error', () => tcp.destroy());
}

export function serve(options: ProxyOptions): Promise<Server> {
  const log = (text: string) => {
    if (!options.quiet) {
      console.log(new Date().toISOString().slice(11, 19), text);
    }
  };

  const webSockets = new WebSocketServer({
    noServer: true,
    maxPayload: MAX_MESSAGE,
    perMessageDeflate: false,
    handleProtocols: (offered) => offered.has('binary') && 'binary',
  });
  let connections = 0;

  const server = createServer((_, response) => {
    response.writeHead(426, { 'Content-Type': 'text/plain', Upgrade: 'websocket' });
    response.end('A WebSocket proxy for Flash sockets: /host/port\n');
  });

  server.on('upgrade', (request: IncomingMessage, incoming: Duplex, head: Buffer) => {
    const refuse = (status: string) => {
      log('refused: ' + status);
      incoming.end(`HTTP/1.1 ${status}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
    };

    incoming.on('error', () => incoming.destroy());

    const target = parseTarget(request.url);
    if (!target) {
      refuse('400 Bad address');
    } else if (options.origins.length && !options.origins.includes(request.headers.origin ?? '')) {
      refuse('403 Origin not allowed');
    } else if (!isAllowed(target, options.allow)) {
      refuse('403 Address not allowed');
    } else if (connections >= options.max) {
      refuse('503 Too many connections');
    } else {
      open(target);
    }

    // The answer waits for the server's: a refused connection is a WebSocket that never opens, as the player expects
    function open(to: Target) {
      const name = `${to.host}:${to.port}${to.secure ? ' (TLS)' : ''}`;
      let connected = false;
      const tcp = connect(to, () => {
        connected = true;
        clearTimeout(timer);
        log(name + ' connected');
        webSockets.handleUpgrade(request, incoming, head, (web) => join(web, tcp, incoming));
      });
      const timer = setTimeout(() => tcp.destroy(new Error('timed out')), CONNECT_TIMEOUT_MS);

      connections++;
      incoming.on('close', () => tcp.destroy());
      tcp.on('error', (e) => {
        log(`${name}: ${e.message}`);
        if (!connected) {
          refuse('502 No connection');
        }
      });
      tcp.on('close', () => {
        connections--;
        clearTimeout(timer);
      });
    }
  });

  return new Promise((resolve, reject) => {
    server.on('error', reject);
    server.listen(options.listen, options.host, () => resolve(server));
  });
}

async function main(): Promise<void> {
  const options = parseOptions(process.argv.slice(2));
  if (!options.allow.length) {
    throw new Error(
      "Say what may be reached, for example: --allow game.example.com:843,9339   (or --allow '*:*' for everything, on your own computer only)",
    );
  }

  const { port } = (await serve(options)).address() as net.AddressInfo;
  console.log(`ws://${options.host}:${port}/{host}/{port}?tls={tls}`);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  main().catch((e: Error) => {
    console.error(e.message);
    process.exit(2);
  });
}
