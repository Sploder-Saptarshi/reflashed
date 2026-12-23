// Reads Ruffle's test corpus (tests/tests/swfs in its repository): a folder with a test.toml is a test, or several.

import { existsSync, readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { inflateSync, constants } from 'node:zlib';
import { parse } from 'smol-toml';
import type { RuffleInputEvent, SocketEvent } from './protocol';

export interface Approximations {
  epsilon?: number;
  max_relative?: number;
}

/** What is read of a test.toml, or of one of its subtests. */
interface TestOptions {
  num_ticks?: number;
  /** Milliseconds. */
  tick_rate?: number;
  swf_path?: string;
  output_path?: string;
  input_path?: string;
  approximations?: Approximations;
  known_failure?: unknown;
  log_fetch?: boolean;
  shared_objects?: Record<string, { load?: string | boolean }>;
  player_options?: {
    version?: number;
    runtime?: string;
    viewport_dimensions?: { width: number; height: number; scale_factor?: number };
  };
  subtests?: Record<string, TestOptions>;
}

export interface RuffleCase {
  name: string;
  folder: string;
  swf: string;
  ticks: number;
  fps: number;
  expected: string;
  input: RuffleInputEvent[] | null;
  approximations?: Approximations;
  size?: [width: number, height: number, scale: number];
  isAir: boolean;
  isKnownFailure: boolean;
  playerVersion?: number;
  /** Files with SharedObjects that are there from the start. */
  sharedObjects: [name: string, file: string][];
  /** Starts with the SharedObjects of a first run. */
  runsTwice: boolean;
  logsFetch: boolean;
  sockets: SocketEvent[] | null;
}

const DEFAULT_FPS = 24;

export const normalized = (text: string) =>
  text
    .replace(/^\uFEFF/, '')
    .replace(/\r\n?/g, '\n')
    .trimEnd();

const readJson = <T>(file: string): T | null =>
  existsSync(file) ? (JSON.parse(readFileSync(file, 'utf8')) as T) : null;

/** Frames a second, from the SWF's header. */
function frameRate(swf: Buffer): number {
  let body: Buffer = swf.subarray(8);
  try {
    if (swf[0] === 'C'.charCodeAt(0)) {
      body = inflateSync(body, { finishFlush: constants.Z_SYNC_FLUSH });
    } else if (swf[0] === 'Z'.charCodeAt(0)) {
      return DEFAULT_FPS;
    }
  } catch {
    return DEFAULT_FPS;
  }

  const rectangleBytes = Math.ceil((5 + 4 * (body[0] >> 3)) / 8);
  return (body.length > rectangleBytes + 1 && body.readUInt16LE(rectangleBytes) / 256) || DEFAULT_FPS;
}

/** The variants to run: all, but only the newest of those that differ by the player's version ("fp9", "fp32"). */
function variants({ subtests }: TestOptions): [name: string, options: TestOptions][] {
  if (!subtests) {
    return [['', {}]];
  }

  const all = Object.entries(subtests);
  if (all.length > 1 && all.every(([name]) => /^fp\d+$/.test(name))) {
    const version = ([name]: [string, unknown]) => Number(name.slice(2));
    return [all.reduce((newest, one) => (version(one) > version(newest) ? one : newest))];
  }

  return all;
}

function readCase(root: string, folder: string, variant: string, options: TestOptions, own: TestOptions) {
  const inFolder = (name: string) => path.join(folder, name);
  const output = inFolder(options.output_path ?? 'output.txt');
  const swf = inFolder(options.swf_path ?? 'test.swf');
  if (!existsSync(output) || !existsSync(swf)) {
    return null;
  }

  const { version, runtime, viewport_dimensions: viewport } = options.player_options ?? {};
  const test: RuffleCase = {
    name: path.relative(root, folder) + (variant && `#${variant}`),
    folder,
    swf,
    ticks: options.num_ticks || 1,
    fps: options.tick_rate ? 1000 / options.tick_rate : frameRate(readFileSync(swf)),
    expected: normalized(readFileSync(output, 'utf8')),
    input: readJson(inFolder(options.input_path ?? 'input.json')),
    approximations: options.approximations,
    size: viewport && [viewport.width, viewport.height, viewport.scale_factor ?? 1],
    isAir: runtime === 'AIR',
    isKnownFailure: !!options.known_failure,
    playerVersion: version,
    sharedObjects: Object.entries(options.shared_objects ?? {})
      .map(([name, { load }]): [string, string] => [name, inFolder(`${load}.sol`)])
      .filter(([, file]) => existsSync(file)),
    runsTwice: Object.values(own.shared_objects ?? {}).some(({ load }) => load),
    logsFetch: !!options.log_fetch,
    sockets: readJson(inFolder('socket.json')),
  };
  return test;
}

function readFolder(root: string, folder: string): RuffleCase[] {
  const common = parse(readFileSync(path.join(folder, 'test.toml'), 'utf8')) as TestOptions;

  return variants(common).flatMap(([name, own]) => {
    const options = {
      ...common,
      ...own,
      player_options: { ...common.player_options, ...own.player_options },
    };
    return readCase(root, folder, name, options, own) ?? [];
  });
}

export function readCases(root: string): RuffleCase[] {
  const visit = (folder: string): RuffleCase[] => {
    const entries = readdirSync(folder, { withFileTypes: true });
    if (entries.some(({ name }) => name === 'test.toml')) {
      return readFolder(root, folder);
    }

    return entries
      .filter((entry) => entry.isDirectory())
      .map(({ name }) => name)
      .sort()
      .flatMap((name) => visit(path.join(folder, name)));
  };

  return visit(root);
}
