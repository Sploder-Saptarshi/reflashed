// Runs Ruffle's SWF tests on Reflashed: each has the trace output of Adobe's player.
//
//   RUFFLE=<clone of github.com/ruffle-rs/ruffle> npm run test:ruffle -- [options] [<regular expression for the names>]
//
//   --jobs <n>       pages at a time (4)
//   --every <n>      only each nth test
//   --list <file>    only the tests named in it, one on a line
//   --interpreter    ActionScript 3 in the interpreter
//   --show <n>       n lines of the difference of each test that does not pass
//   --results <file> all results, as JSON (build/ruffle.json)
//
// compare.ts explains the verdicts.

import { spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { chromium, type Browser, type Page } from '@playwright/test';
import { fromRoot } from '../../scripts/paths';
import { CHROMIUM } from '../lib/browser';
import { TestServer } from '../lib/server';
import { bundleTracePage } from './bundle';
import { readCases, type RuffleCase } from './cases';
import { judge, withoutBoundary, type Verdict } from './compare';
import type { TraceJob, TraceResult } from './protocol';
import { serveTracePage, TRACE_PAGE } from './serve';

/** A page is thrown away after so many tests, and after each failure. */
const TESTS_IN_A_PAGE = 40;
const HANG = 90_000;
const PROGRESS_EVERY = 100;
const MAX_OUTPUT = 4e6;

const { values: options, positionals } = parseArgs({
  allowPositionals: true,
  options: {
    jobs: { type: 'string', default: '4' },
    every: { type: 'string', default: '1' },
    list: { type: 'string' },
    interpreter: { type: 'boolean', default: false },
    show: { type: 'string' },
    results: { type: 'string', default: fromRoot('build/ruffle.json') },
  },
});

const root = path.join(process.env.RUFFLE ?? '', 'tests/tests/swfs');

interface Outcome {
  name: string;
  verdict: Verdict;
  error: string | null;
  ms: number;
  isKnownFailure: boolean;
  isAir: boolean;
  playerVersion?: number;
  /** Of tests that do not pass. */
  details?: { output: string; expected: string; other: string[]; folder: string };
}

function selectedCases(): RuffleCase[] {
  const pattern = new RegExp(positionals[0] ?? '');
  const listed = options.list && new Set(readFileSync(options.list, 'utf8').split('\n'));

  return readCases(root)
    .filter(({ name }) => pattern.test(name) && (!listed || listed.has(name)))
    .filter((_, i) => i % Number(options.every) === 0);
}

const jobFor = (test: RuffleCase): TraceJob => ({
  url: 't/' + path.relative(root, test.swf).split(path.sep).map(encodeURIComponent).join('/'),
  ticks: test.ticks,
  fps: test.fps,
  expect: test.expected,
  input: test.input,
  size: test.size,
  fetchLog: test.logsFetch,
  sockets: test.sockets,
  load: test.runsTwice && !test.sharedObjects.length,
  sols: test.sharedObjects.map(([name, file]) => [name, readFileSync(file, 'base64')]),
  file: test.expected.includes('localWithFile'),
  jit: !options.interpreter,
});

function showDifference(expected: string, output: string, lines: number): void {
  const folder = mkdtempSync(path.join(tmpdir(), 'ruffle-'));
  const [theirs, ours] = [path.join(folder, 'expected'), path.join(folder, 'output')];
  writeFileSync(theirs, expected + '\n');
  writeFileSync(ours, output + '\n');
  const { stdout } = spawnSync('diff', [theirs, ours], { encoding: 'utf8' });
  console.log(stdout.split('\n').slice(0, lines).join('\n'));
  rmSync(folder, { recursive: true });
}

function summary(outcomes: Outcome[]): string {
  const counts = new Map<Verdict, number>();
  for (const { verdict } of outcomes) {
    counts.set(verdict, (counts.get(verdict) ?? 0) + 1);
  }

  return [...counts].map(([verdict, count]) => `${verdict} ${count}`).join(', ');
}

class Runner {
  private readonly outcomes: Outcome[] = [];
  private readonly started = Date.now();
  private next = 0;

  constructor(
    private readonly browser: Browser,
    private readonly pageUrl: string,
    private readonly tests: RuffleCase[],
  ) {}

  async run(): Promise<void> {
    await Promise.all(Array.from({ length: Number(options.jobs) }, () => this.work()));
    this.save();
    console.log(`${this.outcomes.length} tests: ${summary(this.outcomes)}`);
  }

  private async openPage(): Promise<Page> {
    // the time zone and the screen of the recordings
    const context = await this.browser.newContext({
      timezoneId: 'Asia/Kathmandu',
      screen: { width: 1536, height: 864 },
    });
    const page = await context.newPage();
    await page.goto(this.pageUrl);
    return page;
  }

  private async work(): Promise<void> {
    let page: Page | null = null;
    let used = 0;

    while (this.next < this.tests.length) {
      const test = this.tests[this.next++];
      if (!page) {
        page = await this.openPage();
        used = 0;
      }

      const result = await this.trace(page, test);
      this.record(test, result);

      if (result.err || ++used >= TESTS_IN_A_PAGE) {
        await page
          .context()
          .close()
          .catch(() => {});
        page = null;
      }
    }
  }

  private async trace(page: Page, test: RuffleCase): Promise<TraceResult> {
    let timer: NodeJS.Timeout | undefined;
    const hang = new Promise<never>((_resolve, reject) => {
      timer = setTimeout(() => reject(new Error('hang')), HANG);
    });

    try {
      return await Promise.race([page.evaluate((job) => window.run(job), jobFor(test)), hang]);
    } catch (e) {
      return { out: '', other: [], late: null, err: (e as Error).message.slice(0, 200), ms: 0 };
    } finally {
      clearTimeout(timer);
    }
  }

  private record(test: RuffleCase, result: TraceResult): void {
    if (test.logsFetch) {
      result.out = withoutBoundary(result.out);
      test.expected = withoutBoundary(test.expected);
    }

    const verdict = judge(result, test);
    const { name, isKnownFailure, isAir, playerVersion, expected, folder } = test;
    const { out, other, err, ms } = result;

    this.outcomes.push({
      name,
      verdict,
      error: err,
      ms,
      isKnownFailure,
      isAir,
      playerVersion,
      details:
        verdict === 'PASS'
          ? undefined
          : { output: out.slice(0, MAX_OUTPUT), expected: expected.slice(0, MAX_OUTPUT), other, folder },
    });

    if (options.show && verdict !== 'PASS') {
      console.log(verdict, name, err ?? '');
      showDifference(expected, out, Number(options.show));
    }

    const { length } = this.outcomes;
    if (length % PROGRESS_EVERY === 0) {
      this.save();
      const seconds = Math.round((Date.now() - this.started) / 1000);
      console.log(`${length}/${this.tests.length} in ${seconds} s: ${summary(this.outcomes)}`);
    }
  }

  private save(): void {
    const sorted = [...this.outcomes].sort((a, b) => (a.name < b.name ? -1 : 1));
    mkdirSync(path.dirname(options.results), { recursive: true });
    writeFileSync(options.results, JSON.stringify(sorted, null, 1));
  }
}

if (!process.env.RUFFLE) {
  console.error('RUFFLE: where is the clone of github.com/ruffle-rs/ruffle?');
  process.exit(2);
}

await bundleTracePage();
const server = await new TestServer().start();
server.folder('/t/', root);
serveTracePage(server);

const browser = await chromium.launch({ ...CHROMIUM, args: [...CHROMIUM.args!, '--mute-audio'] });
await new Runner(browser, server.url(TRACE_PAGE), selectedCases()).run();
await browser.close();
await server.stop();
