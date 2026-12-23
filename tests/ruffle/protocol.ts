// What the trace tests give to their page (page/index.ts) and get from it.

export interface SocketEvent {
  type: 'Disconnect' | 'Send' | 'Receive' | 'WaitForDisconnect';
  payload?: number[];
  expected?: number[];
}

/** An event of Ruffle's input.json. */
export interface RuffleInputEvent {
  type: string;
  pos?: [x: number, y: number];
  btn?: 'Left' | 'Right' | 'Middle';
  index?: number;
  lines?: number;
  pixels?: number;
  key?: RuffleKey;
  codepoint?: string;
  code?: string;
  text?: string;
}

export type RuffleKey = string | { Char?: string; Numpad?: string };

export interface TraceJob {
  /** The movie, relative to the page. */
  url: string;
  /** How many frames, at how many a second. */
  ticks: number;
  fps: number;
  /** The run ends early once this is the output. */
  expect: string | null;
  input?: RuffleInputEvent[] | null;
  /** May take longer than 25 seconds. */
  long?: boolean;
  jit?: boolean;
  /** The window, and its device pixel ratio. */
  size?: [width: number, height: number, scale?: number];
  flashVars?: string;
  stack?: number;
  /** The movie believes that it is a local file. */
  file?: boolean;
  /** Requests and links go to the output, as Ruffle's test navigator logs them. */
  fetchLog?: boolean;
  /** What a socket server does. */
  sockets?: SocketEvent[] | null;
  /** Or a real one: a WebSocket proxy. */
  proxy?: string;
  /** SharedObjects that are there from the start: names and base64. */
  sols?: [name: string, base64: string][];
  /** Played twice, with the SharedObjects of the first run in the second. */
  load?: boolean;
}

export interface TraceResult {
  /** What the movie traced. */
  out: string;
  /** The first lines of the player's own log. */
  other: string[];
  /** How many lines there were when the ticks were over; null: none came later. */
  late: number | null;
  err: string | null;
  /** Milliseconds. */
  ms: number;
}
