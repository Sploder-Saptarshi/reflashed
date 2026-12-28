// Zip files and brotli copies.

import { createHash } from 'node:crypto';
import { readdir, readFile, rename, rm, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { promisify } from 'node:util';
import { brotliCompress, constants } from 'node:zlib';
import { zipSync, type Zippable } from 'fflate';

const compress = promisify(brotliCompress);

/**
 * The smallest, which takes minutes for a site; the tests, which only look that the copies are served, ask for less.
 */
const BROTLI_QUALITY = Number(process.env.BROTLI_QUALITY ?? 11);

const brotliSettings = (data: Uint8Array, windowBits: number) => ({
  params: {
    [constants.BROTLI_PARAM_QUALITY]: BROTLI_QUALITY,
    [constants.BROTLI_PARAM_LGWIN]: windowBits,
    [constants.BROTLI_PARAM_SIZE_HINT]: data.length,
  },
});

export async function brotli(data: Uint8Array, windowBits = 22): Promise<Uint8Array> {
  return compress(data, brotliSettings(data, windowBits));
}

/**
 * brotli() of a large file, kept beside it as <file>.<hash>.br and reused while the bytes and the settings are the
 * same: a player takes a minute.
 * Not when the tests ask for less, which would throw the good copy away.
 */
export async function brotliKept(file: string, windowBits: number): Promise<Uint8Array> {
  const data = await readFile(file);
  if (BROTLI_QUALITY !== 11) {
    return brotli(data, windowBits);
  }

  // brotli's version too: another one may pack differently
  const settings = JSON.stringify([brotliSettings(data, windowBits), process.versions.brotli]);
  const hash = createHash('sha256').update(settings).update(data).digest('hex');
  const kept = `${file}.${hash}.br`;
  try {
    return await readFile(kept);
  } catch {
    // not compressed yet
  }

  const compressed = await brotli(data, windowBits);
  const folder = path.dirname(file);
  for (const name of await readdir(folder)) {
    if (name.startsWith(path.basename(file) + '.') && name.endsWith('.br')) {
      await rm(path.join(folder, name), { force: true });
    }
  }

  // whole or not at all: a build that is stopped must not leave a part under that name
  await writeFile(kept + '.new', compressed);
  await rename(kept + '.new', kept);
  return compressed;
}

/** The files in a folder and those below, with their paths from it. */
export async function listFiles(dir: string): Promise<string[]> {
  const entries = await readdir(dir, { recursive: true, withFileTypes: true });
  return entries
    .filter((entry) => entry.isFile())
    .map((entry) => path.relative(dir, path.join(entry.parentPath ?? entry.path, entry.name)))
    .sort();
}

/**
 * Zips a folder's files, under `prefix`: all, or those `keep` takes. What is compressed already is stored.
 * `beside`: further files by name, with their text, outside `prefix`.
 */
export async function zipFolder(
  dir: string,
  zip: string,
  prefix = '',
  keep: (file: string) => boolean = () => true,
  beside: Record<string, string> = {},
): Promise<void> {
  const files: Zippable = {};
  for (const file of (await listFiles(dir)).filter(keep)) {
    const name = prefix + file.split(path.sep).join('/');
    files[name] = [await readFile(path.join(dir, file)), { level: file.endsWith('.br') ? 0 : 9 }];
  }

  for (const [name, text] of Object.entries(beside)) {
    files[name] = Buffer.from(text);
  }

  const bytes = zipSync(files);
  await writeFile(zip, bytes);
  console.log(`${zip}  ${(bytes.length / 1e6).toFixed(1)} MB`);
}
