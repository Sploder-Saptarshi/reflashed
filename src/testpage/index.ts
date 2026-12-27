// The test page: plays one SWF without <reflashed-player>, for the tests and for debugging:
//
//   air.html?swf=<address>       and any of
//   wasm=<address>               another player
//   size=<W>x<H>  fit  dpr=<n>   the stage's size: this, the window's, or the SWF's own
//   flashvars  quality  allowscriptaccess  allownetworking  pageurl      as for a page's movie
//   jit=0                        ActionScript 3 in the interpreter
//   hwvideo=0|any                H.264 never, or on whatever decoder the browser has
//   test                         keeps the drawing buffer; opens no links; storage=allow answers for the Settings panel
//   nostore                      no SharedObjects
//   log=0                        no log on the page
//   stack[=<n>]  trace  tracen=<n>  jittrace=<n>  lctrace  vfstrace  astrace  verbose  fontlog  gllog  glerrors
//                                more in the log
//
// window.player is the player; its `log` has the last lines.

import type { GLSignatures } from '../gl/signatures';
import type { FlashPlayer } from '../player/options';

type TestPlayer = Partial<FlashPlayer> & { log: string[] };

const MAX_LINES = 400;

const query = new URLSearchParams(location.search);
const canvas = document.getElementById('stage') as HTMLCanvasElement;
const lines: string[] = [];
const player: TestPlayer = { canvas, log: lines, frames: 0, busyMs: 0, ready: false, error: null };
Object.assign(window, { player });

function log(text: string): void {
  lines.push(text);
  if (lines.length > MAX_LINES) {
    lines.shift();
  }

  if (query.get('log') !== '0') {
    document.getElementById('log')!.textContent = lines.join('\n');
  }

  console.log(text);
}

async function download(address: string): Promise<Response> {
  const response = await fetch(address);
  if (!response.ok) {
    throw new Error(`${address}: HTTP ${response.status}`);
  }

  return response;
}

async function run(): Promise<void> {
  if (query.has('stack')) {
    Error.stackTraceLimit = 200;
  }

  const swfUrl = new URL(query.get('swf') ?? '', location.href).href;
  const [wasm, sigs, moreSigs, swf] = await Promise.all([
    download(query.get('wasm') || 'assets/reflashed.wasm').then((r) => r.arrayBuffer()),
    download('assets/gles2_sigs.json').then((r) => r.json() as Promise<GLSignatures>),
    download('assets/gl_extra.json').then((r) => r.json() as Promise<GLSignatures>),
    download(swfUrl).then((r) => r.arrayBuffer()),
  ]);

  const header = await window.SwfSize!.parse(new Uint8Array(swf));
  let [width, height] = (query.get('size') || '').split('x').map(Number);
  const size = (): [number, number] => {
    if (query.has('fit')) {
      return [innerWidth, innerHeight];
    }

    if (width > 0 && height > 0) {
      return [width, height];
    }

    return header && header.w > 0 ? [header.w, header.h] : [1024, 768];
  };

  const isTest = query.has('test');
  await window.ReflashedEngine!.start(canvas, {
    player,
    swf,
    swfUrl,
    wasm,
    sigs: { ...sigs, ...moreSigs },
    assets: new URL('assets/', location.href).href,
    size,
    dpr: query.has('dpr') ? Number(query.get('dpr')) : undefined,
    log,
    flashVars: query.get('flashvars') || '',
    quality: query.get('quality') || undefined,
    allowScriptAccess: query.get('allowscriptaccess') || undefined,
    allowNetworking: query.get('allownetworking') || undefined,
    pageUrl: query.get('pageurl') || undefined,
    jit: query.get('jit') !== '0',
    hwVideo: query.get('hwvideo') === '0' ? false : query.get('hwvideo') || true,
    store: query.has('nostore') ? null : undefined,
    test: isTest,
    openURL: isTest ? () => {} : undefined,
    storageRequest: isTest ? (request) => request.answer(query.get('storage') === 'allow') : undefined,
    stack: query.get('stack') ? Number(query.get('stack')) || 1 : 0,
    trace: query.has('trace'),
    traceN: Number(query.get('tracen')) || 3,
    jitTrace: Number(query.get('jittrace')) || 0,
    lcTrace: query.has('lctrace'),
    vfsTrace: query.has('vfstrace'),
    asTrace: query.has('astrace'),
    verbose: query.has('verbose'),
    fontLog: query.has('fontlog'),
    glLog: query.has('gllog'),
  });

  // the tests give the stage a new size with player.resize(width, height)
  const resize = player.resize!;
  player.resize = (newWidth?: number, newHeight?: number) => {
    if (newWidth && newHeight) {
      [width, height] = [newWidth, newHeight];
    }

    resize();
  };
  if (query.has('fit')) {
    addEventListener('resize', () => resize());
  }
}

run().catch((e: Error) => {
  player.error = e.message;
  log(`error: ${e.message}\n${e.stack || ''}`);
});
