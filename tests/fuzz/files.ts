// Plays damaged copies of movies, and keeps those that trap or hang. A seed always does the same damage.
//
//   npm run fuzz:files -- [options] <movie.swf>...
//
//   --first <seed>   the first seed (0)
//   --count <n>      how many (100)
//   --data           the files are what movies load: pictures, MP3, FLV, MP4 or anything else. fuzzdata.swf loads them.
//   --out <folder>   for the files that go wrong (build/fuzz)
//   --hang <s>       a movie has so long (40)
//   --stack <lines>  of the stack
//   --show           every result
//
// Scripts that never end are not reported: the player ends them.

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { inflateSync } from 'node:zlib';
import type { Browser, Page } from '@playwright/test';
import { fromRoot } from '../../scripts/paths';
import { createRandom } from '../lib/random';
import { TestServer } from '../lib/server';
import { bundleTracePage } from '../ruffle/bundle';
import type { TraceJob, TraceResult } from '../ruffle/protocol';
import { serveTracePage, TRACE_PAGE } from '../ruffle/serve';
import { runSeeds, TRAP, withTimeout } from './runs';

const { values: options, positionals: files } = parseArgs({
  allowPositionals: true,
  options: {
    first: { type: 'string', default: '0' },
    count: { type: 'string', default: '100' },
    data: { type: 'boolean', default: false },
    out: { type: 'string', default: fromRoot('build/fuzz') },
    hang: { type: 'string', default: '40' },
    stack: { type: 'string', default: '0' },
    show: { type: 'boolean', default: false },
  },
});

/** The start of a SWF, which is left alone: it says how long the file is. */
const SWF_HEADER = 8;
const MAX_CHANGES = 12;
const MAX_COPY = 16;
const RUNS_PER_BROWSER = 25;

/** How fuzzdata.swf reads a file (its FlashVar k). */
const KINDS: Record<string, string> = {
  '.png': 'pic',
  '.jpg': 'pic',
  '.gif': 'pic',
  '.swf': 'swf',
  '.mp3': 'mp3',
  '.flv': 'video',
  '.mp4': 'video',
  '.f4v': 'video',
};

/** A SWF without its compression, so that the damage is to the movie. Null: it is compressed otherwise. */
function readSwf(file: string): Buffer | null {
  const swf = readFileSync(file);
  switch (swf.toString('latin1', 0, 3)) {
    case 'FWS':
      return swf;
    case 'CWS':
      return Buffer.concat([
        Buffer.from('FWS'),
        swf.subarray(3, SWF_HEADER),
        inflateSync(swf.subarray(SWF_HEADER)),
      ]);
    default:
      return null;
  }
}

function damage(original: Buffer, start: number, seed: number): Buffer {
  const random = createRandom(seed);
  const file = Buffer.from(original);
  const anywhere = () => start + random(file.length - start);
  const changes = 1 + random(1 + random(MAX_CHANGES));

  for (let i = 0; i < changes; i++) {
    const at = anywhere();
    switch (random(5)) {
      case 0:
        file[at] = random(256);
        break;
      case 1:
        file[at] ^= 1 << random(8);
        break;
      case 2:
        file[at] = [0, 127, 128, 255][random(4)];
        break;
      case 3:
        // a big number, or a negative one
        file.fill(255, at, at + 1);
        file.fill([127, 255][random(2)], at + 1, at + 2);
        break;
      default: {
        const from = anywhere();
        file.copy(file, at, from, from + 1 + random(MAX_COPY));
      }
    }
  }

  return file;
}

const originals = files.flatMap((file) => {
  const content = options.data ? readFileSync(file) : readSwf(file);
  return content?.length ? [{ name: path.basename(file), extension: path.extname(file), content }] : [];
});
if (!originals.length) {
  console.error('Which files?');
  process.exit(2);
}

let served: Buffer = Buffer.alloc(0);
let page: Page | null = null;

async function play(browser: Browser, job: TraceJob): Promise<TraceResult> {
  if (!page || page.isClosed() || page.context().browser() !== browser) {
    page = await browser.newPage();
    await page.goto(server.url(TRACE_PAGE));
  }

  try {
    return await withTimeout(
      page.evaluate((job) => window.run(job), job),
      Number(options.hang) * 1000,
    );
  } catch (e) {
    return { out: '', other: [], late: null, err: (e as Error).message, ms: 0 };
  }
}

async function run(browser: Browser, seed: number): Promise<string | null> {
  const { name, extension, content } = originals[seed % originals.length];
  served = damage(content, options.data ? 0 : SWF_HEADER, seed);

  // an address of its own for each: the player keeps what it has loaded
  const address = `damaged/${seed}${extension}`;
  const movie = options.data
    ? {
        url: 'movies/fuzzdata.swf',
        flashVars: `f=../${address}&k=${KINDS[extension] ?? 'data'}`,
        ticks: 30,
      }
    : { url: address, ticks: 12 };
  const { out, other, err } = await play(browser, {
    ...movie,
    fps: 24,
    // it never says this: all frames are played
    expect: '\0',
    stack: Number(options.stack),
  });

  const lines = [err ?? '', ...other, ...out.split('\n')].filter((line) => TRAP.test(line));
  if (options.show) {
    console.log(seed, name, err ?? 'ok', options.data ? out : '');
  }

  if (!lines.length) {
    return null;
  }

  mkdirSync(options.out, { recursive: true });
  const kept = path.join(options.out, `${seed}${extension}`);
  writeFileSync(kept, served);
  return `${name}: ${lines.join('\n')}\n  kept as ${kept}`;
}

await bundleTracePage();
const server = await new TestServer().start();
serveTracePage(server);
server.on(/^\/damaged\//, (_request, response) => {
  response.writeHead(200, { 'content-length': served.length }).end(served);
});

const bad = await runSeeds({
  first: Number(options.first),
  count: Number(options.count),
  perBrowser: RUNS_PER_BROWSER,
  run,
});
await server.stop();
process.exitCode = bad ? 1 : 0;
