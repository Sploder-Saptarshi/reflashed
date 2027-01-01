// The outlines of TrueType glyphs, as canvas paths in font units.

import { listOf } from '../../common/list-of';
import { sum } from '../../common/sum';

/** A font's tables by their tags. */
export type TableMap = Map<number, Uint8Array>;

interface Point {
  x: number;
  y: number;
  isOnCurve: boolean;
}

type Contour = Point[];
/** [xx, yx, xy, yy, dx, dy], as for CanvasRenderingContext2D.transform(). */
type Transform = [number, number, number, number, number, number];

/** A composite glyph's parts can be composite again. */
const MAX_DEPTH = 8;
const GLYPH_HEADER = 10;

// a simple glyph's flags of a point
const ON_CURVE = 1;
const X_IS_BYTE = 2;
const Y_IS_BYTE = 4;
const REPEAT = 8;
/** With a byte: it is positive; without: the same as before. */
const X_SAME_OR_POSITIVE = 16;
const Y_SAME_OR_POSITIVE = 32;

// a composite glyph's flags of a part
const ARGS_ARE_WORDS = 1;
const ARGS_ARE_OFFSETS = 2;
const HAS_SCALE = 8;
const MORE_PARTS = 0x20;
const HAS_XY_SCALE = 0x40;
const HAS_2X2 = 0x80;

/** A table's tag: its four letters. */
export const tag = (name: string) => sum([...name].map((letter, i) => letter.charCodeAt(0) * 256 ** (3 - i)));

const viewOf = (bytes: Uint8Array) => new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);

/** Reads big-endian numbers one after the other. */
class Reader {
  constructor(
    private readonly view: DataView,
    private at: number,
  ) {}

  skip(bytes: number): void {
    this.at += bytes;
  }

  uint8(): number {
    return this.view.getUint8(this.at++);
  }

  int8(): number {
    return this.view.getInt8(this.at++);
  }

  uint16(): number {
    this.at += 2;
    return this.view.getUint16(this.at - 2);
  }

  int16(): number {
    this.at += 2;
    return this.view.getInt16(this.at - 2);
  }

  /** A signed number with 14 bits after the point. */
  fixed(): number {
    return this.int16() / 0x4000;
  }
}

/** The tables of a font file. */
export function readTables(file: Uint8Array): TableMap {
  const view = viewOf(file);
  const tables: TableMap = new Map();

  for (let i = 0; i < view.getUint16(4); i++) {
    const entry = 12 + i * 16;
    const offset = view.getUint32(entry + 8);
    tables.set(view.getUint32(entry), file.subarray(offset, offset + view.getUint32(entry + 12)));
  }

  return tables;
}

/**
 * A font's ascent and descent at a size, in whole pixels as Flash Player on Windows has them: those of the `OS/2` table,
 * else of `hhea`.
 */
export function lineMetrics(tables: TableMap, size: number): [ascent: number, descent: number] | null {
  const [head, hhea, os2] = ['head', 'hhea', 'OS/2'].map((name) => tables.get(tag(name)));
  if (!head || !hhea) {
    return null;
  }

  const [ascent, descent] = os2
    ? [viewOf(os2).getUint16(74), viewOf(os2).getUint16(76)]
    : [viewOf(hhea).getInt16(4), -viewOf(hhea).getInt16(6)];
  const scale = size / viewOf(head).getUint16(18);
  return [Math.round(ascent * scale), Math.round(descent * scale)];
}

/** The character of each glyph, from the Unicode subtable (format 4). */
export function readChars(tables: TableMap): Map<number, string> {
  const chars = new Map<number, string>();
  const cmap = viewOf(tables.get(tag('cmap'))!);
  for (let i = 0; i < cmap.getUint16(2); i++) {
    const at = cmap.getUint32(4 + i * 8 + 4);
    if (cmap.getUint16(4 + i * 8) !== 3 || cmap.getUint16(at) !== 4) {
      continue;
    }

    const size = cmap.getUint16(at + 6);
    for (let segment = 0; segment < size; segment += 2) {
      const last = cmap.getUint16(at + 14 + segment);
      const first = cmap.getUint16(at + 16 + size + segment);
      const delta = cmap.getInt16(at + 16 + 2 * size + segment);
      const rangeAt = at + 16 + 3 * size + segment;
      const range = cmap.getUint16(rangeAt);

      for (let code = first; code <= last && code < 0xffff; code++) {
        const found = range ? cmap.getUint16(rangeAt + range + 2 * (code - first)) : code;
        const glyph = found ? (found + delta) & 0xffff : 0;
        if (glyph && !chars.has(glyph)) {
          chars.set(glyph, String.fromCharCode(code));
        }
      }
    }
  }

  return chars;
}

function readFlags(reader: Reader, count: number): number[] {
  const flags: number[] = [];
  while (flags.length < count) {
    const flag = reader.uint8();
    const repeats = flag & REPEAT ? reader.uint8() : 0;
    for (let i = 0; i <= repeats && flags.length < count; i++) {
      flags.push(flag);
    }
  }

  return flags;
}

function readCoordinates(reader: Reader, flags: number[], isByte: number, isSameOrPositive: number) {
  let value = 0;
  return flags.map((flag) => {
    if (flag & isByte) {
      const distance = reader.uint8();
      value += flag & isSameOrPositive ? distance : -distance;
    } else if (!(flag & isSameOrPositive)) {
      value += reader.int16();
    }

    return value;
  });
}

function readSimpleGlyph(reader: Reader, contourCount: number): Contour[] {
  const ends = listOf(contourCount, () => reader.uint16());
  const instructions = reader.uint16();
  reader.skip(instructions);

  const flags = readFlags(reader, contourCount ? ends[contourCount - 1] + 1 : 0);
  const xs = readCoordinates(reader, flags, X_IS_BYTE, X_SAME_OR_POSITIVE);
  const ys = readCoordinates(reader, flags, Y_IS_BYTE, Y_SAME_OR_POSITIVE);
  const points = flags.map((flag, i) => ({ x: xs[i], y: ys[i], isOnCurve: !!(flag & ON_CURVE) }));

  return ends.map((end, i) => points.slice(i ? ends[i - 1] + 1 : 0, end + 1));
}

function readTransform(reader: Reader, flags: number): Transform {
  let [dx, dy] = flags & ARGS_ARE_WORDS ? [reader.int16(), reader.int16()] : [reader.int8(), reader.int8()];

  // points to match, else: the fonts here do not
  if (!(flags & ARGS_ARE_OFFSETS)) {
    dx = dy = 0;
  }

  if (flags & HAS_SCALE) {
    const scale = reader.fixed();
    return [scale, 0, 0, scale, dx, dy];
  }

  if (flags & HAS_XY_SCALE) {
    return [reader.fixed(), 0, 0, reader.fixed(), dx, dy];
  }

  if (flags & HAS_2X2) {
    return [reader.fixed(), reader.fixed(), reader.fixed(), reader.fixed(), dx, dy];
  }

  return [1, 0, 0, 1, dx, dy];
}

const transformPoint =
  ([xx, yx, xy, yy, dx, dy]: Transform) =>
  ({ x, y, isOnCurve }: Point): Point => ({
    x: xx * x + xy * y + dx,
    y: yx * x + yy * y + dy,
    isOnCurve,
  });

const middle = (a: Point, b: Point): Point => ({
  x: (a.x + b.x) / 2,
  y: (a.y + b.y) / 2,
  isOnCurve: true,
});

/** Quadratic curves; between two points off the curve there is one on it, in the middle. */
function addContour(path: Path2D, contour: Contour): void {
  const first = contour.findIndex((point) => point.isOnCurve);
  const start = first < 0 ? middle(contour[0], contour[contour.length - 1]) : contour[first];
  let control: Point | null = null;

  const goTo = (point: Point) => {
    if (control) {
      path.quadraticCurveTo(control.x, control.y, point.x, point.y);
    } else {
      path.lineTo(point.x, point.y);
    }
  };

  path.moveTo(start.x, start.y);
  for (let i = 1; i <= contour.length; i++) {
    const point = contour[(first + i) % contour.length];
    if (point.isOnCurve) {
      goTo(point);
      control = null;
    } else {
      if (control) {
        goTo(middle(control, point));
      }

      control = point;
    }
  }

  if (control) {
    goTo(start);
  }

  path.closePath();
}

export class TrueTypeFont {
  readonly unitsPerEm: number;
  private readonly glyphs: DataView;
  private readonly locations: DataView;
  private readonly hasLongLocations: boolean;
  private readonly paths = new Map<number, Path2D | null>();

  private constructor(head: Uint8Array, loca: Uint8Array, glyf: Uint8Array) {
    const header = viewOf(head);
    this.unitsPerEm = header.getUint16(18);
    this.hasLongLocations = header.getInt16(50) !== 0;
    this.locations = viewOf(loca);
    this.glyphs = viewOf(glyf);
  }

  /** null when the font has no TrueType outlines. */
  static from(tables: TableMap): TrueTypeFont | null {
    const [head, loca, glyf] = ['head', 'loca', 'glyf'].map((name) => tables.get(tag(name)));
    return head && loca && glyf ? new TrueTypeFont(head, loca, glyf) : null;
  }

  /** A glyph's outline; null when it has none, like a space. */
  getPath(glyph: number): Path2D | null {
    let path = this.paths.get(glyph);
    if (path === undefined) {
      const contours = this.readGlyph(glyph, 0).filter((contour) => contour.length);
      path = contours.length ? new Path2D() : null;
      for (const contour of contours) {
        addContour(path!, contour);
      }

      this.paths.set(glyph, path);
    }

    return path;
  }

  private locationOf(glyph: number): number {
    return this.hasLongLocations
      ? this.locations.getUint32(glyph * 4)
      : this.locations.getUint16(glyph * 2) * 2;
  }

  private readGlyph(glyph: number, depth: number): Contour[] {
    const locationCount = this.locations.byteLength >> (this.hasLongLocations ? 2 : 1);
    if (glyph + 1 >= locationCount || depth > MAX_DEPTH) {
      return [];
    }

    const start = this.locationOf(glyph);
    if (this.locationOf(glyph + 1) <= start || start + GLYPH_HEADER > this.glyphs.byteLength) {
      return [];
    }

    const contourCount = this.glyphs.getInt16(start);
    const reader = new Reader(this.glyphs, start + GLYPH_HEADER);
    return contourCount >= 0 ? readSimpleGlyph(reader, contourCount) : this.readCompositeGlyph(reader, depth);
  }

  private readCompositeGlyph(reader: Reader, depth: number): Contour[] {
    const contours: Contour[] = [];
    let flags: number;
    do {
      flags = reader.uint16();
      const part = reader.uint16();
      const transform = transformPoint(readTransform(reader, flags));
      contours.push(...this.readGlyph(part, depth + 1).map((contour) => contour.map(transform)));
    } while (flags & MORE_PARTS);

    return contours;
  }
}
