// Device fonts. The player lays text out from a font's TrueType tables, which it asks for by the family's or the font's
// PostScript name. Pages cannot read the system's fonts, so each name stands for one of the Liberation fonts (they have
// the measures of Arial, Times New Roman and Courier New), or one that the page gives.

import { fetchBytesSync } from '../../common/fetch-sync';
import { errorMessage } from '../host/context';
import { readTables, type TableMap } from './truetype';

/** A font's tables, by the name the player asks with. Empty when it cannot be had. */
export type FontTables = (font: string) => TableMap;

interface FontOptions {
  /** The folder with fonts/. */
  assets: string;
  /** In place of `assets`. */
  readAsset?: (name: string) => Uint8Array | null;
  /** The page's own: addresses by names. */
  own?: Record<string, string>;
  log: (text: string) => void;
  logFonts?: boolean;
}

/** What AIR for iOS asks for when a movie wants the device's fonts. */
const DEVICE_FONTS: [asked: RegExp, name: string][] = [
  [/^helvetica/, '_sans'],
  [/^timesnewromanps/, '_serif'],
  [/^couriernewps/, '_typewriter'],
];

/** By address, for all players of the page. */
const files = new Map<string, TableMap>();

function chooseFile(name: string): string {
  const isBold = /bold|black|heavy|semibold|demi/.test(name);
  const isItalic = /italic|oblique/.test(name);

  let family = 'Sans';
  if (/courier|mono|typewriter|consol|menlo|monaco|lucida console/.test(name)) {
    family = 'Mono';
  } else if (/times|serif|georgia|garamond|palatino|cambria|book|roman/.test(name) && !/sans/.test(name)) {
    family = 'Serif';
  }

  const style = (isBold ? 'Bold' : '') + (isItalic ? 'Italic' : '') || 'Regular';
  return `fonts/Liberation${family}-${style}.ttf`;
}

export function createFontTables({ assets, readAsset, own = {}, log, logFonts }: FontOptions): FontTables {
  const ownFonts = new Map(Object.entries(own).map(([name, url]) => [name.toLowerCase(), url]));
  const known = new Map<string, TableMap>();

  const findOwn = (name: string): string | undefined => {
    const family = name.replace(/[-,\s]*(bold|italic|oblique|regular)+/g, '').trim();
    const device = DEVICE_FONTS.find(([asked]) => asked.test(name))?.[1];
    return ownFonts.get(name) || ownFonts.get(family) || (device && ownFonts.get(device));
  };

  /** `asset`: its name when it is one of ours. */
  const load = (url: string, asset?: string): TableMap => {
    let tables = files.get(url);
    if (!tables) {
      tables = new Map();
      try {
        const bytes = asset && readAsset ? readAsset(asset) : fetchBytesSync(url);
        tables = bytes ? readTables(bytes) : tables;
      } catch (e) {
        log(`font ${url}: ${errorMessage(e)}`);
      }

      files.set(url, tables);
    }

    return tables;
  };

  return (font) => {
    let tables = known.get(font);
    if (!tables) {
      const name = font.toLowerCase();
      const ownUrl = findOwn(name);
      const asset = ownUrl ? undefined : chooseFile(name);
      const url = ownUrl ? new URL(ownUrl, document.baseURI).href : new URL(asset!, assets).href;

      tables = load(url, asset);
      known.set(font, tables);
      if (logFonts) {
        log(`font ${font} -> ${url}`);
      }
    }

    return tables;
  };
}
