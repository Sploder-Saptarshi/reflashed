// Device fonts. The player lays text out from a font's TrueType tables, which it asks for by the family's or the font's
// PostScript name. A name stands for a font that the page gives, else for the installed one (system-fonts.ts), else for
// one of the Liberation fonts. Those have the measures of Arial, Times New Roman and Courier New, so these three are
// laid out with them everywhere.

import { fetchBytesSync } from '../../common/fetch-sync';
import { errorMessage } from '../host/context';
import {
  fallbackFont,
  isInstalled,
  type Style,
  systemFont,
  systemOutlines,
  type SystemText,
} from './system-fonts';
import { readChars, readTables, type TableMap } from './truetype';

export interface FontTables {
  /** A font's tables, by the name the player asks with. Empty when it cannot be had. */
  (font: string): TableMap;
  /** How to draw the glyphs of these tables, when not from their outlines. */
  textOf: (tables: TableMap) => SystemText | undefined;
}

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

/** The names that AIR for iOS gives to Arial, Times New Roman and Courier New, and to _sans, _serif and _typewriter. */
const LIBERATION: [asked: RegExp, family: string][] = [
  [/^(arial(mt|-(bold|italic|bolditalic)mt)?|helvetica(-(bold|oblique|boldoblique))?)$/i, 'Arial'],
  [/^timesnewromanps(-(bold|italic|bolditalic))?mt$/i, 'Times New Roman'],
  [/^couriernewps(-(bold|italic|bolditalic))?mt$/i, 'Courier New'],
];

/** The fonts that AIR for iOS falls back on, for scripts that a font lacks. */
const FALLBACK = /^(stheiti|hirakaku|applesdgothic|arialunicode|thonburi)| (sangam )?mn$/i;

/** The other families of AIR's list whose PostScript names have no spaces. */
const SPACED: Record<string, string> = { trebuchetms: 'Trebuchet MS', trebuchet: 'Trebuchet MS' };

/**
 * What the player asks for: "Tahoma", "Verdana-Bold", "Tahoma,BI" (font_style.c), or both marks at once. `name` is
 * without the letters.
 */
function parseName(font: string): { name: string; family: string; style: Style } {
  const [, name, letters = ''] = /^(.*?)(?:,(BI|B|I))?$/.exec(font)!;
  const [, base, words = ''] = /^(.*?)(?:-((?:Bold|Italic|Oblique)+))?$/.exec(name)!;
  const marks = `${letters} ${words}`;
  return {
    name,
    family: SPACED[base.toLowerCase()] ?? base,
    style: { bold: /B/.test(marks), italic: /I|Oblique/.test(marks) },
  };
}

/** By address, for all players of the page. */
const files = new Map<string, TableMap>();
/** The installed ones by the name asked for, and how their glyphs are drawn: for all players too. */
const installed = new Map<string, TableMap | null>();
const texts = new WeakMap<TableMap, SystemText>();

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

  const loadOwn = (url: string) => load(new URL(url, document.baseURI).href);
  const loadOurs = (name: string) => {
    const asset = chooseFile(name);
    return load(new URL(asset, assets).href, asset);
  };

  /** The tables for an installed font; null when there is none for this name. */
  const findInstalled = (font: string): TableMap | null => {
    const { name, family, style } = parseName(font);
    const measured = LIBERATION.find(([asked]) => asked.test(name))?.[1];

    if (FALLBACK.test(font)) {
      return keep(fallbackFont(navigator.language));
    }

    if (measured) {
      const ours = loadOurs(name.toLowerCase());
      if (!ours.size) {
        return null;
      }

      // Without the real font, ours are drawn: but for letters that have to be shaped and ordered, which only the
      // system does. A copy of the tables, as other names may have the same file without that.
      const text = systemOutlines(measured, style, readChars(ours));
      return keep({
        tables: new Map(ours),
        text: isInstalled(measured) ? text : { ...text, isShapedOnly: true },
      });
    }

    const system = isInstalled(family) ? systemFont(family, style) : null;
    return system && keep(system);
  };

  const find = (font: string): [TableMap, string] => {
    const own = findOwn(font.toLowerCase());
    if (own) {
      return [loadOwn(own), own];
    }

    // all of AIR's fallbacks are one font
    const key = FALLBACK.test(font) ? 'fallback' : font;
    let system = installed.get(key);
    if (system === undefined) {
      system = findInstalled(font);
      installed.set(key, system);
    }

    return system ? [system, 'installed'] : [loadOurs(font.toLowerCase()), chooseFile(font.toLowerCase())];
  };

  const tablesOf = (font: string): TableMap => {
    let tables = known.get(font);
    if (!tables) {
      const [found, source] = find(font);
      tables = found;
      known.set(font, tables);
      if (logFonts) {
        log(`font ${font} -> ${source}`);
      }
    }

    return tables;
  };

  return Object.assign(tablesOf, { textOf: (tables: TableMap) => texts.get(tables) });
}

function keep({ tables, text }: { tables: TableMap; text: SystemText }): TableMap {
  texts.set(tables, text);
  return tables;
}
