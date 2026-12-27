// The page of the trace tests: window.run() plays a movie and gives what it traced. Ruffle's test corpus (../run.ts)
// and the recordings of Adobe's player (tests/movies/adobe) use it. The movies run one after the other in the same
// page.

import type { FileQuery, FlashPlayer, OpenUrl } from '../../../src/player/options';
import type { TraceJob, TraceResult } from '../protocol';
import { playInput } from './input';
import { createFetch, createSocketServer, readBeside, realFetch } from './network';
import { sleep } from './sleep';

declare global {
  interface Window {
    run(job: TraceJob): Promise<TraceResult>;
  }
}

/** The player's address of a SharedObject. */
const SHARED_OBJECTS = 'reflashed:so:/Documents/#SharedObjects/AAAAAAAA/#';
const NSLOG = '[NSLog] ';
const MAX_OTHER_LINES = 40;

type Store = Pick<Storage, 'getItem' | 'setItem' | 'removeItem' | 'key' | 'length'>;

function createStore(): Store {
  const items = new Map<string, string>();
  return {
    getItem: (key) => items.get(key) ?? null,
    setItem: (key, value) => void items.set(key, String(value)),
    removeItem: (key) => void items.delete(key),
    key: (index) => [...items.keys()][index] ?? null,
    get length() {
      return items.size;
    },
  };
}

async function get(address: string): Promise<Response> {
  const response = await realFetch(address);
  if (!response.ok) {
    throw new Error(`${address}: HTTP ${response.status}`);
  }

  return response;
}

async function loadPlayer() {
  const [wasm, sigs, extraSigs] = await Promise.all([
    get('/assets/reflashed.wasm').then((response) => response.arrayBuffer()),
    get('/assets/gles2_sigs.json').then((response) => response.json()),
    get('/assets/gl_extra.json').then((response) => response.json()),
  ]);

  return { wasm: await WebAssembly.compile(wasm), sigs: { ...sigs, ...extraSigs } };
}

let playerFiles: ReturnType<typeof loadPlayer> | undefined;

/** Ruffle's file dialogs (its ui.rs): a filter or a file name says what the user does. */
async function fileDialog({ kind, name, filters }: FileQuery): Promise<unknown> {
  await sleep(1);
  if (kind === 'save') {
    return name === 'debug-success.txt' ? { name, write: () => {} } : null;
  }

  if (!filters.some(({ description }) => description === 'debug-select-success')) {
    return null;
  }

  const names = kind === 'open' ? ['test.txt'] : ['test1.txt', 'test2.txt', 'test3.txt'];
  return names.map((fileName) => ({
    name: fileName,
    bytes: new TextEncoder().encode('Hello, World!'),
    date: Date.UTC(2000, 9, 25, 4, 5, 6),
  }));
}

/** A link, as Ruffle's test navigator logs it. */
function linkInLog(url: string, target: string, post?: Uint8Array | null): string[] {
  const lines = ['Navigator::navigate_to_url:', `  URL: ${url}`, `  Target: ${target}`];
  if (!post) {
    return lines;
  }

  const parameters = [...new URLSearchParams(new TextDecoder().decode(post))];
  return [...lines, '  Method: POST', ...parameters.map(([name, value]) => `  Param: ${name}=${value}`)];
}

/** What a movie traces, and when its ticks were over. */
class Output {
  readonly lines: string[] = [];
  readonly other: string[] = [];
  late: number | null = null;
  private begun = 0;

  /** The ticks count from the first line, or from the start of the player. */
  constructor(private readonly duration: number) {}

  begin(): void {
    this.begun ||= performance.now();
  }

  readonly log = (text: string) => {
    if (!text.startsWith(NSLOG)) {
      this.other.push(text);
      return;
    }

    const line = text.slice(NSLOG.length).replace(/\n$/, '');
    // the interpreter's own remark
    if (/^ *function-scope = /.test(line)) {
      return;
    }

    this.begin();
    if (this.late === null && performance.now() - this.begun > this.duration) {
      this.late = this.lines.join('\n').split('\n').length;
    }

    this.lines.push(line);
  };

  get text(): string {
    return this.lines.join('\n').replace(/\r\n?/g, '\n').trimEnd();
  }
}

/** The longest a job may take, in milliseconds. */
function patience({ ticks, long }: TraceJob, fps: number): number {
  const wanted = (ticks / fps) * 1000 * 1.15 + 1500;
  if (long) {
    return wanted;
  }

  return Math.min(wanted, fps < 1 ? 45_000 : 25_000);
}

async function waitForEnd(job: TraceJob, player: Partial<FlashPlayer>, output: Output, fps: number) {
  const limit = patience(job, fps);
  const started = performance.now();
  let isFed = !job.input;

  if (job.input) {
    const isRunning = () => !!player.running && !player.error;
    sleep(3000 / fps + 100)
      .then(() => playInput(player.host!, job.input!, fps, isRunning))
      .catch((e: Error) => output.other.push(`input: ${e.stack || e.message}`))
      .finally(() => {
        isFed = true;
      });
  }

  let from = started;
  while (!player.error) {
    await sleep(30);
    const now = performance.now();

    if (!isFed) {
      // some time is left after the last event
      from = Math.max(from, now - limit + 600);
      if (now - started > 60_000) {
        return;
      }
    } else if (now - from > limit || (output.text === job.expect && now - from > Math.min(limit, 250))) {
      return;
    }
  }
}

async function play(job: TraceJob, store: Store): Promise<TraceResult> {
  const started = performance.now();
  const { wasm, sigs } = await (playerFiles ??= loadPlayer());

  const fps = Math.min(Math.max(job.fps || 24, 0.2), 120);
  const output = new Output(((job.ticks - 0.3) / fps) * 1000);
  const { lines } = output;

  const canvas = document.createElement('canvas');
  document.body.append(canvas);
  const player: Partial<FlashPlayer> = { canvas, frames: 0 };
  let failure: string | null = null;

  const openURL: OpenUrl = (url, target, post) => {
    output.other.push(`openURL ${url}`);
    if (job.fetchLog) {
      lines.push(...linkInLog(url, target, post));
    }
  };

  let socketProxy: string | ReturnType<typeof createSocketServer> | undefined = job.proxy;
  if (!socketProxy && (job.sockets || job.fetchLog)) {
    socketProxy = createSocketServer(job.sockets ?? [], job.fetchLog ? lines : null);
  }

  try {
    const swf = new Uint8Array(await (await get(job.url)).arrayBuffer());
    const header = await window.SwfSize!.parse(swf);
    const [width, height, dpr = 1] = job.size ?? (header && header.w > 0 ? [header.w, header.h] : [550, 400]);

    window.fetch = createFetch(job, lines);
    await window.ReflashedEngine!.start(canvas, {
      swf,
      swfUrl: job.file ? `file:///${job.url.replace(/.*\//, '')}` : new URL(job.url, location.href).href,
      flashVars: job.flashVars,
      wasm,
      sigs,
      assets: new URL('/assets/', location.href).href,

      size: () => [width, height],
      dpr,
      keys: document.createElement('div'),
      eiTarget: {},

      store,
      storageRequest: (request) => request.answer(true),
      openURL,
      fileDialog,
      fetchSync: job.file ? (relativeUrl) => readBeside(relativeUrl, job) : undefined,
      socketProxy,

      jit: job.jit !== false,
      projector: true,
      test: true,
      player,
      stack: job.stack,
      asTrace: true,
      verbose: !!job.proxy,
      log: output.log,
    });
    output.begin();

    await waitForEnd(job, player, output, fps);
  } catch (e) {
    failure = e instanceof Error ? e.message : String(e);
  }

  try {
    player.stop?.();
  } catch {
    // it has crashed already
  }

  canvas.remove();
  window.fetch = realFetch;

  return {
    out: output.text,
    other: output.other.slice(0, MAX_OTHER_LINES),
    late: output.late,
    err: player.error || failure,
    ms: Math.round(performance.now() - started),
  };
}

window.run = async (job) => {
  const store = createStore();
  for (const [name, base64] of job.sols ?? []) {
    store.setItem(`${SHARED_OBJECTS}${name.replace('//', '/')}.sol`, base64);
  }

  if (job.load) {
    await play({ ...job, expect: null }, store);
    await sleep(100);
  }

  return play(job, store);
};
