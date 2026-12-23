// Ruffle's `fontSources`, TrueType files known by the names in them, and `defaultFonts`, which says which of them stand
// for _sans, _serif and _typewriter.

import { errorText } from '../../messages';
import { pageFetch } from '../fetch';
import { lower, type RuffleConfig } from './config';

const TRUETYPE = [0x10000, 0x74727565 /* true */];
const NAME_TABLE = 0x6e616d65;
const MACINTOSH = 1;
const FAMILY = 1;
const FULL_NAME = 4;
const POSTSCRIPT_NAME = 6;

/** The names in a TrueType file's `name` table. */
function fontNames(file: ArrayBuffer): string[] {
  const data = new DataView(file);
  if (!TRUETYPE.includes(data.getUint32(0))) {
    return [];
  }

  const names = new Set<string>();
  const tableCount = data.getUint16(4);
  for (let i = 0; i < tableCount; i++) {
    const entry = 12 + i * 16;
    if (data.getUint32(entry) === NAME_TABLE) {
      readNameTable(data, data.getUint32(entry + 8), names);
    }
  }

  return [...names];
}

function readNameTable(data: DataView, table: number, names: Set<string>): void {
  const count = data.getUint16(table + 2);
  const texts = table + data.getUint16(table + 4);
  for (let i = 0; i < count; i++) {
    const record = table + 6 + i * 12;
    if (![FAMILY, FULL_NAME, POSTSCRIPT_NAME].includes(data.getUint16(record + 6))) {
      continue;
    }

    const start = texts + data.getUint16(record + 10);
    const bytes = new Uint8Array(data.buffer, start, data.getUint16(record + 8));
    const isMac = data.getUint16(record) === MACINTOSH;
    names.add(new TextDecoder(isMac ? 'macintosh' : 'utf-16be').decode(bytes));
  }
}

type FontUrls = [name: string, url: string][];
const loaded = new Map<string, Promise<FontUrls>>();

async function loadFont(address: string): Promise<FontUrls> {
  try {
    const file = await (await pageFetch(address)).arrayBuffer();
    const url = URL.createObjectURL(new Blob([file]));
    return fontNames(file).map((name) => [name, url]);
  } catch (e) {
    console.info(`[Reflashed] font ${address}: ${errorText(e)}`);
    return [];
  }
}

const DEVICE_FONTS = { sans: '_sans', serif: '_serif', typewriter: '_typewriter' };

/** The option `fonts` for a Ruffle config, or null if it has none. */
export async function loadFonts(config: RuffleConfig): Promise<Record<string, string> | null> {
  const fonts: Record<string, string> = {};
  for (const source of (config.fontSources as string[] | null) || []) {
    const address = new URL(source, document.baseURI).href;
    if (!loaded.has(address)) {
      loaded.set(address, loadFont(address));
    }

    Object.assign(fonts, Object.fromEntries((await loaded.get(address))!));
  }

  const find = (name: string) => Object.entries(fonts).find(([known]) => lower(known) === lower(name))?.[1];
  const defaults = (config.defaultFonts || {}) as Record<string, string[] | undefined>;
  for (const [kind, deviceFont] of Object.entries(DEVICE_FONTS)) {
    const url = defaults[kind]?.map(find).find(Boolean);
    if (url) {
      fonts[deviceFont] = url;
    }
  }

  return Object.keys(fonts).length ? fonts : null;
}
