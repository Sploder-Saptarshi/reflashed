// Builds the test movies from their sources:
//
//   npm run movies                 all that are committed, over them (ten seconds)
//   npm run movies -- drag m3d     these
//
// The sources are in the src/ beside the movies: Haxe for ActionScript 3 (needs haxe 4: apt-get install haxe), and
// *.ts with ActionScript 1 or 2, which tests/lib/swf compiles.
//
// Movies that no automatic test plays (benchmarks, comparisons by eye) are not committed: they go to build/movies/, and
// are built only when they are named.
//
// The first lines of a Haxe source say what is built of it:
//   // movie: swf=11.8 size=320:240 fps=12
// and may have name=<not the file's name>, colour=<background, RRGGBB> and defs=<define>,<define>.

import { execFile } from 'node:child_process';
import { existsSync } from 'node:fs';
import { cp, mkdir, mkdtemp, readdir, readFile, rm, writeFile } from 'node:fs/promises';
import { availableParallelism, tmpdir } from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';
import { fromRoot } from '../../scripts/paths';
import { as2loader } from '../movies/adobe/src/as2loader';
import { as2Movies } from '../movies/corpus/src/as2';
import { avm1Movies } from '../movies/src/avm1';
import { basicMovies } from '../movies/src/basic';
import { scriptedMovies } from '../movies/src/scripted';
import { pageapi } from '../movies/src/pageapi';

const run = promisify(execFile);
const BUILD = fromRoot('build/movies');

interface Movie {
  name: string;
  file: string;
  isCommitted: boolean;
  build: () => Promise<void>;
}

function movieIn(folder: string, name: string, build: (file: string) => Promise<void>): Movie {
  const committed = fromRoot(folder, `${name}.swf`);
  const isCommitted = existsSync(committed);
  const file = isCommitted ? committed : path.join(BUILD, `${name}.swf`);
  return { name, file, isCommitted, build: () => build(file) };
}

const written = (folder: string, movies: Record<string, Uint8Array>): Movie[] =>
  Object.entries(movies).map(([name, swf]) => movieIn(folder, name, (file) => writeFile(file, swf)));

/** Haxe wants a class in a file of its name, and the corpus' harness (T.hx) and assets/ beside it. */
async function compileHaxe(sourceFile: string, options: string[], file: string): Promise<void> {
  const source = await readFile(sourceFile, 'utf8');
  const beforeMain = source.slice(0, source.search(/static function main\b/));
  const mainClass = [...beforeMain.matchAll(/^\s*(?:@\S+ )*class (\w+)/gm)].at(-1)![1];
  const work = await mkdtemp(path.join(tmpdir(), 'movie-'));
  try {
    await writeFile(path.join(work, `${mainClass}.hx`), source);
    for (const shared of ['T.hx', 'assets']) {
      const from = path.join(path.dirname(sourceFile), shared);
      if (existsSync(from)) {
        await cp(from, path.join(work, shared), { recursive: true });
      }
    }

    await run('haxe', ['-swf', file, '-main', mainClass, ...options], { cwd: work });
  } finally {
    await rm(work, { recursive: true, force: true });
  }
}

async function haxeMovies(folder: string): Promise<Movie[]> {
  const movies: Movie[] = [];
  const sources = fromRoot(folder, 'src');
  for (const file of (await readdir(sources)).filter((one) => one.endsWith('.hx'))) {
    const sourceFile = path.join(sources, file);
    const source = await readFile(sourceFile, 'utf8');
    for (const [, line] of source.matchAll(/^\/\/ movie: (.*)$/gm)) {
      const settings = Object.fromEntries(line.split(' ').map((one) => one.split('=')));
      const { name = file.slice(0, -'.hx'.length), swf, size, fps, colour = 'ffffff', defs } = settings;
      const defines = [`swf-header=${size}:${fps}:${colour}`, ...(defs?.split(',') ?? [])];
      const options = ['-swf-version', swf, ...defines.flatMap((define) => ['-D', define])];
      movies.push(movieIn(folder, name, (output) => compileHaxe(sourceFile, options, output)));
    }
  }

  return movies;
}

const all = [
  ...(await haxeMovies('tests/movies')),
  ...(await haxeMovies('tests/movies/corpus')),
  ...(await haxeMovies('tests/movies/adobe')),
  ...written('tests/movies', { ...basicMovies, pageapi, ...scriptedMovies }),
  ...written('tests/movies/corpus', as2Movies),
  ...written('tests/movies/adobe', { as2loader }),
  ...written('tests/movies/avm1', avm1Movies),
];

const names = process.argv.slice(2);
const unknown = names.filter((name) => !all.some((movie) => movie.name === name));
if (unknown.length) {
  throw new Error(`no such movie: ${unknown.join(', ')}. There are ${all.map(({ name }) => name).join(' ')}`);
}

await mkdir(BUILD, { recursive: true });
const waiting = all.filter(({ name, isCommitted }) => (names.length ? names.includes(name) : isCommitted));

async function buildWaiting(): Promise<void> {
  for (let movie = waiting.shift(); movie; movie = waiting.shift()) {
    try {
      await movie.build();
      console.log(path.relative(fromRoot('.'), movie.file));
    } catch (error) {
      const { stderr, message } = error as Error & { stderr?: string };
      console.error(`${movie.name}: ${stderr || message}`);
      process.exitCode = 1;
    }
  }
}

await Promise.all(Array.from({ length: availableParallelism() }, buildWaiting));
