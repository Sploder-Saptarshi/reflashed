// Where things are: the repository, what gets built, and the native build's folder.

import { existsSync } from 'node:fs';
import { homedir } from 'node:os';
import path from 'node:path';

export const ROOT = path.resolve(
  import.meta.dirname ?? path.dirname(new URL(import.meta.url).pathname),
  '..',
);

export const fromRoot = (...parts: string[]) => path.join(ROOT, ...parts);

/** Where builds go: build/, or the folder of its own that each test run has (playwright.config.ts). */
export const OUT = process.env.REFLASHED_OUT ?? fromRoot('build');

/** The scripts and data of the player as the tests serve them; the site is made from it. */
export const WEB = path.join(OUT, 'web');
export const SITE = path.join(OUT, 'site');
export const EXTENSIONS = path.join(OUT, 'extension');
export const USERSCRIPT = path.join(OUT, 'reflashed.user.js');

/**
 * The native build's folder (native/build/all.sh; docs/HOWTO.md). It holds Adobe's code and data: nothing of it is ever
 * committed.
 */
export const WORK = process.env.W ?? path.join(homedir(), 'reflashed-build/work');

const { REFLASHED_WASM, REFLASHED_WASM_NT, REFLASHED_WASM_MT, THREADS, SETTINGS_SWF, DING_WAV } = process.env;

/** THREADS=1: the tests run on pages that may share memory, with the player that has helper threads for all of them. */
export const IS_ISOLATED = !!THREADS;

/** reflashed.wasm as released, the same with helper threads, and without wasm tail calls. */
export const PLAYER_WASM_MT = REFLASHED_WASM_MT ?? path.join(WORK, 'threads/player/reflashed.opt.wasm');
export const PLAYER_WASM =
  REFLASHED_WASM ?? (IS_ISOLATED ? PLAYER_WASM_MT : path.join(WORK, 'player/reflashed.opt.wasm'));
export const PLAYER_WASM_NT = REFLASHED_WASM_NT ?? path.join(WORK, 'no-tail-calls/player/reflashed.opt.wasm');

/**
 * Flash Player's own Settings movie (native/avm1/movies/copy_movies.py), and Windows 7's ding
 * (native/build/windows-ding.sh).
 */
export const OPTIONAL_ASSETS = {
  'settings.swf': {
    file: SETTINGS_SWF ?? path.join(WORK, 'avm1/settings.swf'),
    without: 'Settings opens the HTML panel',
  },
  'ding.wav': {
    file: DING_WAV ?? path.join(WORK, 'windows/ding.wav'),
    without: 'the About window makes no sound',
  },
};

/** Those of the optional files that are there, by name; says so when one is not. */
export function optionalAssets(): [name: string, file: string][] {
  return Object.entries(OPTIONAL_ASSETS).flatMap(([name, { file, without }]): [string, string][] => {
    if (existsSync(file)) {
      return [[name, file]];
    }

    console.log(`note: no ${file}: ${without}`);
    return [];
  });
}

/** The extension's packages, one for each range of browsers (extension.ts); the site offers them all. */
export const EXTENSION_PACKAGES = ['chrome', 'firefox', 'chrome95', 'firefox115'] as const;
