// Socket, XMLSocket and RTMP: TCP over WebSockets, through a proxy the page names (platform/system/sockets.h,
// scripts/socket-proxy.ts).

import { decodeText, encodeText } from '../../../common/wasm-memory';
import type { SocketProxy, SocketRoute } from '../../options';
import { errorMessage, type HostContext, type HostImports } from '../context';
import { ByteQueue } from './byte-queue';

const State = { Connecting: 0, Open: 1, Failed: 2, Closed: 3 } as const;

/** With this much still to go out a socket takes no more, as one whose buffer is full. */
const MAX_BUFFERED = 1 << 22;

/** AIR's first bytes on a connection that is to bring the policy file, and what an open server would answer. */
const POLICY_REQUEST = '<policy-file-request/>\0';
const OPEN_POLICY =
  '<cross-domain-policy><allow-access-from domain="*" to-ports="*"/></cross-domain-policy>\0';

interface Connection {
  socket: WebSocket;
  state: number;
  received: ByteQueue;
  /** Its policy file is ours (SocketRoute.skipsPolicy). */
  skipsPolicy: boolean;
}

interface Opened {
  socket: WebSocket;
  skipsPolicy: boolean;
}

const matches = (wanted: string | number | null | undefined, actual: string | number) =>
  wanted === undefined ||
  wanted === null ||
  wanted === '*' ||
  String(wanted).toLowerCase() === String(actual).toLowerCase();

/**
 * What the page's `socketProxy` says about a server: the proxy's address, that and more in a route, a WebSocket of the
 * page's own, or nothing.
 */
function chooseProxy(
  proxy: SocketProxy | undefined,
  host: string,
  port: number,
  isTls: boolean,
): string | SocketRoute | WebSocket | null | undefined {
  if (typeof proxy === 'function') {
    return proxy(host, port, isTls);
  }

  if (typeof proxy === 'string') {
    return proxy;
  }

  const route = proxy?.find((route) => route && matches(route.host, host) && matches(route.port, port));
  return route?.proxyUrl ? route : null;
}

function connect(proxyUrl: string, host: string, port: number, isTls: boolean): WebSocket {
  const values: Record<string, string | number> = { host, port, tls: Number(isTls) };
  const url = proxyUrl.replace(/\{(host|port|tls)\}/g, (_, name: string) => encodeURIComponent(values[name]));

  return new WebSocket(new URL(url, location.href).href.replace(/^http/, 'ws'));
}

export function createSockets({ memory, options, log, logVerbose }: HostContext) {
  const connections = new Map<number, Connection>();
  let lastId = 0;

  const open = (host: string, port: number, isTls: boolean): Opened | null => {
    try {
      const proxy = chooseProxy(options.socketProxy, host, port, isTls);
      if (!proxy) {
        return null;
      }

      if (typeof proxy === 'string') {
        return { socket: connect(proxy, host, port, isTls), skipsPolicy: false };
      }

      return 'proxyUrl' in proxy
        ? { socket: connect(proxy.proxyUrl, host, port, isTls), skipsPolicy: proxy.skipsPolicy === true }
        : { socket: proxy, skipsPolicy: false };
    } catch (e) {
      log('[socket] ' + errorMessage(e));
      return null;
    }
  };

  const closeConnection = (id: number) => {
    const socket = connections.get(id)?.socket;
    connections.delete(id);
    if (!socket) {
      return;
    }

    socket.onmessage = socket.onclose = socket.onerror = socket.onopen = null;
    try {
      socket.close();
    } catch {
      // closed already
    }
  };

  const imports: HostImports = {
    host_sock_open: (hostAt: number, port: number, tls: number) => {
      const host = memory.string(hostAt);
      const opened = open(host, port, !!tls);
      if (!opened) {
        log(`[socket] no proxy for ${host}:${port}`);
        return 0;
      }

      const { socket, skipsPolicy } = opened;

      logVerbose(`[socket] ${host}:${port}${tls ? ' (TLS)' : ''} by ${socket.url || 'the page'}`);

      const id = ++lastId;
      const connection: Connection = {
        socket,
        state: State.Connecting,
        received: new ByteQueue(),
        skipsPolicy,
      };
      connections.set(id, connection);

      const onOpen = () => {
        if (connection.state === State.Connecting) {
          connection.state = State.Open;
        }
      };

      socket.binaryType = 'arraybuffer';
      socket.onopen = onOpen;
      socket.onmessage = ({ data }: MessageEvent<string | ArrayBuffer>) =>
        connection.received.push(typeof data === 'string' ? encodeText(data) : new Uint8Array(data));
      socket.onclose = socket.onerror = () => {
        const wasOpen = connection.state === State.Open || connection.state === State.Closed;
        connection.state = wasOpen ? State.Closed : State.Failed;
      };

      // one the page had open already
      if (socket.readyState === WebSocket.OPEN) {
        onOpen();
      }

      return id;
    },

    host_sock_state: (id: number) => connections.get(id)?.state ?? State.Failed,

    // the bytes to read; -1 when there are none and none will come
    host_sock_avail: (id: number) => {
      const connection = connections.get(id);
      if (!connection) {
        return -1;
      }

      const hasEnded = connection.state === State.Failed || connection.state === State.Closed;
      return connection.received.length || (hasEnded ? -1 : 0);
    },

    host_sock_send: (id: number, at: number, length: number) => {
      const connection = connections.get(id);
      if (connection?.state !== State.Open) {
        return -1;
      }

      if (connection.socket.bufferedAmount > MAX_BUFFERED) {
        return 0;
      }

      const bytes = memory.copy(at, length);
      if (
        connection.skipsPolicy &&
        length === POLICY_REQUEST.length &&
        decodeText(bytes) === POLICY_REQUEST
      ) {
        connection.received.push(encodeText(OPEN_POLICY));
      } else {
        connection.socket.send(bytes);
      }

      return length;
    },

    host_sock_recv: (id: number, at: number, size: number) =>
      connections.get(id)?.received.moveTo(memory, at, size) ?? 0,

    host_sock_close: closeConnection,
  };

  return {
    imports,
    close: () => [...connections.keys()].forEach(closeConnection),
  };
}
