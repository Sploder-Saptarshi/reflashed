// The fonts installed on the visitor's device, which a canvas draws by name without asking for a permission. Their files
// cannot be read, so the player gets tables made from what the canvas measures, and a glyph's number is its character.

import { type TableMap, tag } from './truetype';

/** How to draw a glyph as text. */
export interface SystemText {
  /** The CSS font at a size in pixels. */
  font: (size: number) => string;
  /** null: not a character; the outline in the tables then. */
  charOf: (glyph: number) => string | null;
  /** The glyphs are drawn from the font's outlines, but for shaped text. */
  isShapedOnly?: boolean;
}

export interface Style {
  bold: boolean;
  italic: boolean;
}

const UNITS = 2048;
const GLYPHS = 0xffff;
/** What the tables map: all of the first plane but controls, surrogates and private use. */
const RANGES: [first: number, last: number][] = [
  [0x20, 0x7e],
  [0xa0, 0xd7ff],
  [0xf900, 0xffef],
];
/** Characters a whole em wide: not measured, as there are tens of thousands. */
const WIDE: [first: number, last: number][] = [
  [0x2e80, 0x303e],
  [0x3041, 0x3096],
  [0x30a0, 0xa4cf],
  [0xac00, 0xd7a3],
  [0xf900, 0xfaff],
  [0xff01, 0xff60],
  [0xffe0, 0xffe6],
];
/** For text a font has no glyphs for: the fonts of Windows, macOS and Linux by language, simplified Chinese last. */
const FALLBACKS: [language: RegExp, families: string[]][] = [
  [/^ja/, ['MS UI Gothic', 'Hiragino Kaku Gothic ProN', 'Noto Sans CJK JP']],
  [/^zh-(tw|hk|mo|hant)/i, ['PMingLiU', 'PingFang TC', 'Noto Sans CJK TC']],
  [/^ko/, ['Gulim', 'Apple SD Gothic Neo', 'Noto Sans CJK KR']],
  [/./, ['SimSun', 'PingFang SC', 'Noto Sans CJK SC']],
];
/** Line gaps in ems, which a canvas does not tell; the other fonts of Windows have none. */
const LINE_GAPS: Record<string, number> = { arial: 67 / UNITS, 'times new roman': 87 / UNITS };

const quote = (family: string) => `"${family.replace(/["\\]/g, '\\$&')}"`;

const cssFont = (families: string, { bold, italic }: Style) => {
  const style = `${italic ? 'italic ' : ''}${bold ? 'bold ' : ''}`;
  return (size: number) => `${style}${size}px ${families}`;
};

let measuring: CanvasRenderingContext2D | undefined;

function measure(font: string, text: string): TextMetrics {
  measuring ??= document.createElement('canvas').getContext('2d')!;
  measuring.font = font;
  return measuring.measureText(text);
}

/** Whether a family is installed: text in it then differs from the generic font alone. */
export function isInstalled(family: string): boolean {
  const sample = 'mmmwwwlli10O@&';
  return ['monospace', 'serif'].some(
    (generic) =>
      measure(`72px ${quote(family)}, ${generic}`, sample).width !== measure(`72px ${generic}`, sample).width,
  );
}

const words = (values: number[]) => {
  const bytes = new Uint8Array(values.length * 2);
  const view = new DataView(bytes.buffer);
  values.forEach((value, i) => view.setUint16(i * 2, value & 0xffff));
  return bytes;
};

/** A format 4 subtable in which a glyph's number is its character. */
function identityCmap(): Uint8Array {
  const segments: [number, number][] = [...RANGES, [0xffff, 0xffff]];
  const count = segments.length;
  const log = Math.floor(Math.log2(count));
  const table = [
    ...[0, 1, 3, 1, 0, 12], // one subtable, for Windows and Unicode, at 12
    ...[4, 16 + count * 8, 0, count * 2, 2 ** (log + 1), log, (count - 2 ** log) * 2],
    ...segments.map(([, last]) => last),
    0,
    ...segments.map(([first]) => first),
    // the last segment's character is missing
    ...segments.map(([first]) => (first === 0xffff ? 1 : 0)),
    ...segments.map(() => 0),
  ];

  return words(table);
}

/** A mark alone would be drawn on a dotted circle: its advance is what it adds to a space. */
function advanceOf(font: string, char: string): number {
  return /\p{M}/u.test(char)
    ? measure(font, `\u00a0${char}`).width - measure(font, '\u00a0').width
    : measure(font, char).width;
}

function advances(font: string): Uint8Array {
  const widths = new Uint16Array(GLYPHS).fill(UNITS);
  for (const [first, last] of RANGES) {
    for (let code = first; code <= last; code++) {
      const wide = WIDE.find(([from, to]) => code >= from && code <= to);
      if (wide) {
        code = wide[1];
      } else {
        widths[code] = Math.max(0, Math.round(advanceOf(font, String.fromCharCode(code))));
      }
    }
  }

  const metrics = new Uint8Array(GLYPHS * 4);
  const view = new DataView(metrics.buffer);
  widths.forEach((width, glyph) => view.setUint16(glyph * 4, width));
  return metrics;
}

/** The tables of a font with these families. */
function makeTables(font: string, ascent: number, descent: number, lineGap: number): TableMap {
  const head = new Uint8Array(54);
  new DataView(head.buffer).setUint32(0, 0x10000);
  new DataView(head.buffer).setUint32(12, 0x5f0f3cf5);
  new DataView(head.buffer).setUint16(18, UNITS);

  const hhea = new Uint8Array(36);
  const header = new DataView(hhea.buffer);
  header.setUint32(0, 0x10000);
  header.setInt16(4, ascent);
  header.setInt16(6, -descent);
  header.setInt16(8, lineGap);
  header.setUint16(10, UNITS);
  header.setUint16(34, GLYPHS);

  const maxp = new Uint8Array(32);
  new DataView(maxp.buffer).setUint32(0, 0x10000);
  new DataView(maxp.buffer).setUint16(4, GLYPHS);

  const tables: [string, Uint8Array][] = [
    ['cmap', identityCmap()],
    // no outlines
    ['glyf', new Uint8Array(4)],
    ['head', head],
    ['hhea', hhea],
    ['hmtx', advances(font)],
    ['loca', new Uint8Array((GLYPHS + 1) * 2)],
    ['maxp', maxp],
  ];

  return new Map(tables.map(([name, bytes]) => [tag(name), bytes]));
}

const charOf = (glyph: number) => (glyph ? String.fromCharCode(glyph) : null);

export interface SystemFont {
  tables: TableMap;
  text: SystemText;
}

/** An installed family. null where the browser does not tell a font's ascent and descent (Firefox before 116). */
export function systemFont(family: string, style: Style): SystemFont | null {
  const font = cssFont(quote(family), style);
  const { fontBoundingBoxAscent: ascent, fontBoundingBoxDescent: descent } = measure(font(UNITS), 'x');
  if (ascent === undefined) {
    return null;
  }

  const lineGap = Math.round((LINE_GAPS[family.toLowerCase()] ?? 0) * UNITS);
  return {
    tables: makeTables(font(UNITS), Math.round(ascent), Math.round(descent), lineGap),
    text: { font, charOf },
  };
}

/** For what a font lacks. The browser finds a glyph for each character among all installed fonts. */
export function fallbackFont(language: string): SystemFont {
  const families = FALLBACKS.find(([of]) => of.test(language))![1].concat(FALLBACKS.at(-1)![1]);
  const font = cssFont([...families.map(quote), 'sans-serif'].join(', '), { bold: false, italic: false });

  // the ascent and descent of the Chinese and Japanese fonts of Windows
  return { tables: makeTables(font(UNITS), 1760, 288, 0), text: { font, charOf } };
}

/** An installed family's glyphs in place of the outlines of a font with the same measures. */
export function systemOutlines(family: string, style: Style, chars: Map<number, string>): SystemText {
  return { font: cssFont(quote(family), style), charOf: (glyph) => chars.get(glyph) ?? null };
}
