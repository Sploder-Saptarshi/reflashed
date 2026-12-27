// Socket, XMLSocket and RTMP: TCP over WebSockets, through a proxy the page names (platform/system/sockets.h,
// scripts/socket-proxy.ts).

import { encodeText } from '../../../common/wasm-memory';
import type { SocketProxy } from '../../options';
import { errorMessage, type HostContext, type HostImports } from '../context';
import { ByteQueue } from './byte-queue';

const State = { Connecting: 0, Open: 1, Failed: 2, Closed: 3 } as const;

/** With this much still to go out a socket takes no more, as one whose buffer is full. */
const MAX_BUFFERED = 1 << 22;

interface Connection {
  socket: WebSocket;
  state: number;
  received: ByteQueue;
}

const matches = (wanted: string | number | null | undefined, actual: string | number) =>
  wanted === undefined ||
  wanted === null ||
  wanted === '*' ||
  String(wanted).toLowerCase() === String(actual).toLowerCase();

/**
 * What the page's `socketProxy` says about a server: the proxy's address, a WebSocket of the page's own, or nothing.
 */
function chooseProxy(proxy: SocketProxy | undefined, host: string, port: number, isTls: boolean) {
  if (typeof proxy === 'function') {
    return proxy(host, port, isTls);
  }

  if (typeof proxy === 'string') {
    return proxy;
  }

  return proxy?.find((entry) => matches(entry.host, host) && matches(entry.port, port))?.proxyUrl;
}

function connect(proxyUrl: string, host: string, port: number, isTls: boolean): WebSocket {
  const values: Record<string, string | number> = { host, port, tls: Number(isTls) };
  const url = proxyUrl.replace(/\{(host|port|tls)\}/g, (_, name: string) => encodeURIComponent(values[name]));

  return new WebSocket(new URL(url, location.href).href.replace(/^http/, 'ws'));
}

export function createSockets({ memory, options, log, logVerbose }: HostContext) {
  const connections = new Map<number, Connection>();
  let lastId = 0;

  const open = (host: string, port: number, isTls: boolean): WebSocket | null => {
    try {
      const proxy = chooseProxy(options.socketProxy, host, port, isTls);
      return typeof proxy === 'string' ? connect(proxy, host, port, isTls) : (proxy ?? null);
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
      const socket = open(host, port, !!tls);
      if (!socket) {
        log(`[socket] no proxy for ${host}:${port}`);
        return 0;
      }

      logVerbose(`[socket] ${host}:${port}${tls ? ' (TLS)' : ''} by ${socket.url || 'the page'}`);

      const id = ++lastId;
      const connection: Connection = { socket, state: State.Connecting, received: new ByteQueue() };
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

      connection.socket.send(memory.copy(at, length));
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
