// Bundles the browser code (src/) with esbuild and lays the player's files out:
//
//   reflashed.js        <reflashed-player>: what a page includes
//   js/player.js        the player, loaded when the first movie needs it
//   assets/             tables, fonts and (added by the caller) the player's wasm

import { cp, mkdir, rm, stat } from 'node:fs/promises';
import path from 'node:path';
import esbuild from 'esbuild';
import { fromRoot, optionalAssets } from './paths';

/** The oldest browsers with what the player needs (wasm SIMD and exceptions). */
export const BROWSERS = ['chrome95', 'firefox100', 'safari16.4'];

export const PLAYER_ENTRIES = {
  reflashed: fromRoot('src/element/index.ts'),
  'js/player': fromRoot('src/player/index.ts'),
};

export interface BundleOptions {
  outDir: string;
  /** For the web: smaller, with source maps. The extensions' stores want to read the code. */
  minify?: boolean;
  /** Which players the build has. */
  wasm: { withTailCalls?: string; withoutTailCalls?: string };
  /** Bundles by their names, without .js. */
  entries?: Record<string, string>;
}

const fileSize = async (file: string) => (await stat(file)).size;

export async function bundle({
  outDir,
  minify = false,
  wasm,
  entries = PLAYER_ENTRIES,
}: BundleOptions): Promise<void> {
  await rm(outDir, { recursive: true, force: true });
  await mkdir(outDir, { recursive: true });

  const sizes: Record<string, number> = {};
  if (wasm.withTailCalls) {
    sizes['air_player.wasm'] = await fileSize(wasm.withTailCalls);
  }

  if (wasm.withoutTailCalls) {
    sizes['air_player_nt.wasm'] = await fileSize(wasm.withoutTailCalls);
  }

  await esbuild.build({
    entryPoints: entries,
    outdir: outDir,
    bundle: true,
    format: 'iife',
    target: BROWSERS,
    legalComments: 'inline',
    loader: { '.css': 'text', '.svg': 'text' },
    minify,
    sourcemap: minify,
    logLevel: 'warning',
    define: {
      WASM_BYTES: JSON.stringify(sizes),
      ONLY_NO_TAIL_CALLS: String(!wasm.withTailCalls),
    },
  });
}

/** Tables, fonts and the optional files. */
export async function copyAssets(outDir: string): Promise<void> {
  const assets = path.join(outDir, 'assets');
  await mkdir(assets, { recursive: true });

  const files = [
    fromRoot('src/gl/gles2_sigs.json'),
    fromRoot('reflashed/plat/graphics/gl_extra.json'),
    ...optionalAssets().map(([, file]) => file),
  ];

  await Promise.all([
    cp(fromRoot('src/assets/fonts'), path.join(assets, 'fonts'), { recursive: true }),
    ...files.map((file) => cp(file, path.join(assets, path.basename(file)))),
  ]);
}
