// Zip files and brotli copies.

import { readdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { promisify } from 'node:util';
import { brotliCompress, constants } from 'node:zlib';
import { zipSync, type Zippable } from 'fflate';

const compress = promisify(brotliCompress);

/** The smallest, which takes minutes for a site; the tests, which only look that the copies are served, ask for less. */
const BROTLI_QUALITY = Number(process.env.BROTLI_QUALITY ?? 11);

export async function brotli(data: Uint8Array, windowBits = 22): Promise<Uint8Array> {
  return compress(data, {
    params: {
      [constants.BROTLI_PARAM_QUALITY]: BROTLI_QUALITY,
      [constants.BROTLI_PARAM_LGWIN]: windowBits,
      [constants.BROTLI_PARAM_SIZE_HINT]: data.length,
    },
  });
}

/** The files in a folder and those below, with their paths from it. */
export async function listFiles(dir: string): Promise<string[]> {
  const entries = await readdir(dir, { recursive: true, withFileTypes: true });
  return entries
    .filter((entry) => entry.isFile())
    .map((entry) => path.relative(dir, path.join(entry.parentPath ?? entry.path, entry.name)))
    .sort();
}

/** Zips a folder's files, under `prefix`: all, or those `keep` takes. What is compressed already is stored. */
export async function zipFolder(
  dir: string,
  zip: string,
  prefix = '',
  keep: (file: string) => boolean = () => true,
): Promise<void> {
  const files: Zippable = {};
  for (const file of (await listFiles(dir)).filter(keep)) {
    const name = prefix + file.split(path.sep).join('/');
    files[name] = [await readFile(path.join(dir, file)), { level: file.endsWith('.br') ? 0 : 9 }];
  }

  const bytes = zipSync(files);
  await writeFile(zip, bytes);
  console.log(`${zip}  ${(bytes.length / 1e6).toFixed(1)} MB`);
}
