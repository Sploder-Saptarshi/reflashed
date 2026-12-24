// Writes small SWF files for the tests: movie(options, tags) with the tags that the functions below return.
// The format is Adobe's "SWF File Format Specification", version 19. Places and sizes are in pixels.

import { zlibSync } from 'fflate';
import { compile } from './actionscript';
import { Bits, Bytes, signedBits } from './bytes';

export type Tag = Uint8Array;

/** 0xRRGGBB, or with an alpha of 0 to 255. */
export type Colour = number | { rgb: number; alpha: number };

/** x and y */
export type Point = [number, number];

const TWIPS = 20;

const rgb = (colour: number) => [colour >> 16, (colour >> 8) & 255, colour & 255];
const rgba = (colour: Colour) =>
  typeof colour === 'number' ? [...rgb(colour), 255] : [...rgb(colour.rgb), colour.alpha];

function tag(code: number, body: Iterable<number> = []): Tag {
  const content = new Bytes().append(body);
  const bytes = new Bytes();
  if (content.length < 63) {
    bytes.u16((code << 6) | content.length);
  } else {
    bytes.u16((code << 6) | 63).u32(content.length);
  }

  return bytes.append(content.finish()).finish();
}

const rectangle = (left: number, right: number, top: number, bottom: number) =>
  new Bits().putSized(left, right, top, bottom).finish();

function matrix({ x, y, scale }: { x: number; y: number; scale?: number }): Uint8Array {
  const bits = new Bits();
  if (scale === undefined) {
    bits.put(0, 1);
  } else {
    bits.put(1, 1).putSized(scale * 65536, scale * 65536);
  }

  bits.put(0, 1); // no rotation
  if (x || y) {
    bits.putSized(x, y);
  } else {
    bits.put(0, 5);
  }

  return bits.finish();
}

// --- the movie

export interface MovieOptions {
  version: number;
  width?: number;
  height?: number;
  framesPerSecond?: number;
}

export const showFrame: Tag = tag(1);
const END: Tag = tag(0);

const countFrames = (tags: Tag[]) => tags.filter((one) => one === showFrame).length;

export function movie(options: MovieOptions, tags: Tag[]): Uint8Array {
  const { version, width = 320, height = 240, framesPerSecond = 12 } = options;
  const body = new Bytes()
    .append(rectangle(0, width * TWIPS, 0, height * TWIPS))
    .u16(framesPerSecond << 8, countFrames(tags))
    .append(...tags, END)
    .finish();
  const signature = new TextEncoder().encode('FWS');
  return new Bytes()
    .append(signature)
    .u8(version)
    .u32(body.length + 8)
    .append(body)
    .finish();
}

export const backgroundColour = (colour: number): Tag => tag(9, rgb(colour));

export const frameLabel = (name: string): Tag => tag(43, new Bytes().string(name).finish());

/** ActionScript 1 and 2 of the frame that the next showFrame ends. */
export const actions = (source: string): Tag => tag(12, new Bytes().append(compile(source)).u8(0).finish());

/** A button (DefineButton2) that shows one character in every state, with the code of its on(press). */
export function button(id: number, character: number, onPress: string): Tag {
  const everyState = 0x0f;
  const overUpToOverDown = 0x0004;
  // the character's record, with no transform and no colour transform, and the end of the records
  const records = new Bytes().u8(everyState).u16(character, 1).u8(0).u8(0).u8(0).finish();
  const onlyOrLast = 0;
  return tag(
    34,
    new Bytes()
      .u16(id)
      .u8(0)
      .u16(records.length + 2)
      .append(records)
      .u16(onlyOrLast, overUpToOverDown)
      .append(compile(onPress))
      .u8(0)
      .finish(),
  );
}

/** Offers a symbol to attachMovie. */
export const exportSymbol = (id: number, name: string): Tag =>
  tag(56, new Bytes().u16(1, id).string(name).finish());

// --- what is on the stage

export interface PlaceOptions {
  id: number;
  depth: number;
  x?: number;
  y?: number;
  scale?: number;
  name?: string;
}

export function place({ id, depth, x = 0, y = 0, scale, name }: PlaceOptions): Tag {
  const hasCharacter = 2;
  const hasMatrix = 4;
  const hasName = name === undefined ? 0 : 32;
  const body = new Bytes()
    .u8(hasCharacter | hasMatrix | hasName)
    .u16(depth, id)
    .append(matrix({ x: x * TWIPS, y: y * TWIPS, scale }));
  if (name !== undefined) {
    body.string(name);
  }

  return tag(26, body.finish());
}

/** Moves what is at a depth, or puts another character in its place. */
export function change(depth: number, { id, x = 0, y = 0 }: { id?: number; x?: number; y?: number }): Tag {
  const isMove = 1;
  const hasCharacter = id === undefined ? 0 : 2;
  const hasMatrix = 4;
  const body = new Bytes().u8(isMove | hasCharacter | hasMatrix).u16(depth);
  if (id !== undefined) {
    body.u16(id);
  }

  return tag(26, body.append(matrix({ x: x * TWIPS, y: y * TWIPS })).finish());
}

export const remove = (depth: number): Tag => tag(28, new Bytes().u16(depth).finish());

export const movieClip = (id: number, tags: Tag[]): Tag =>
  tag(
    39,
    new Bytes()
      .u16(id, countFrames(tags))
      .append(...tags, END)
      .finish(),
  );

// --- shapes

/** The records of one closed path with style 1 of the fills and lines, in the units of its points. */
function pathRecords(
  points: Point[],
  { fillSide, hasLine }: { fillSide: 'left' | 'right'; hasLine: boolean },
) {
  const bits = new Bits().put(1, 4).put(1, 4); // the numbers of styles have one bit
  const styleChange = (hasLine ? 8 : 0) | (fillSide === 'right' ? 4 : 2) | 1;
  bits.put(0, 1).put(styleChange, 5);
  bits.putSized(...points[0]);
  bits.put(1, 1);
  if (hasLine) {
    bits.put(1, 1);
  }

  points.forEach(([x, y], i) => {
    const [nextX, nextY] = points[(i + 1) % points.length];
    const width = Math.max(2, signedBits(nextX - x, nextY - y));
    const isStraight = 1;
    const isGeneral = 1; // not only across or down
    bits
      .put(1, 1)
      .put(isStraight, 1)
      .put(width - 2, 4)
      .put(isGeneral, 1)
      .put(nextX - x, width)
      .put(nextY - y, width);
  });
  return bits.put(0, 6).finish();
}

export interface PolygonOptions {
  /** clockwise */
  points: Point[];
  fill: Colour | { bitmap: number; scale: number };
  line?: { width: number; colour: Colour };
}

export function polygon(id: number, { points, fill, line }: PolygonOptions): Tag {
  const inTwips = points.map(([x, y]): Point => [x * TWIPS, y * TWIPS]);
  const xs = inTwips.map(([x]) => x);
  const ys = inTwips.map(([, y]) => y);
  const body = new Bytes()
    .u16(id)
    .append(rectangle(Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)))
    .u8(1);
  if (typeof fill === 'object' && 'bitmap' in fill) {
    const repeatingBitmap = 0x40;
    body
      .u8(repeatingBitmap)
      .u16(fill.bitmap)
      .append(matrix({ x: 0, y: 0, scale: fill.scale * TWIPS }));
  } else {
    body.u8(0).append(rgba(fill));
  }

  body.u8(line ? 1 : 0);
  if (line) {
    body.u16(line.width * TWIPS).append(rgba(line.colour));
  }

  return tag(32, body.append(pathRecords(inTwips, { fillSide: 'right', hasLine: !!line })).finish());
}

/** From 0,0. */
export const box = (
  id: number,
  width: number,
  height: number,
  fill: PolygonOptions['fill'],
  line?: PolygonOptions['line'],
): Tag =>
  polygon(id, {
    points: [
      [0, 0],
      [width, 0],
      [width, height],
      [0, height],
    ],
    fill,
    line,
  });

/** A bitmap from red, green, blue and alpha for each of its pixels. */
export function bitmap(
  id: number,
  width: number,
  height: number,
  pixel: (x: number, y: number) => [number, number, number, number],
): Tag {
  const pixels = new Bytes();
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const [red, green, blue, alpha] = pixel(x, y);
      const premultiplied = [red, green, blue].map((value) => Math.floor((value * alpha) / 255));
      pixels.u8(alpha, ...premultiplied);
    }
  }

  const argb = 5;
  return tag(36, new Bytes().u16(id).u8(argb).u16(width, height).append(zlibSync(pixels.finish())).finish());
}

// --- text

/** A font of 1024 units to the em, whose characters are single polygons, anticlockwise. */
export function font(id: number, name: string, glyphs: Record<string, Point[]>): Tag {
  const outlines = Object.values(glyphs).map((points) =>
    pathRecords(points, { fillSide: 'left', hasLine: false }),
  );
  const hasLayout = 0x80;
  const wideOffsets = 0x08;
  const wideCodes = 0x04;
  const encodedName = new TextEncoder().encode(name);
  const body = new Bytes()
    .u16(id)
    .u8(hasLayout | wideOffsets | wideCodes, 0, encodedName.length)
    .append(encodedName)
    .u16(outlines.length);

  let offset = (outlines.length + 1) * 4;
  for (const outline of outlines) {
    body.u32(offset);
    offset += outline.length;
  }

  body.u32(offset).append(...outlines);
  body.u16(...Object.keys(glyphs).map((character) => character.charCodeAt(0)));

  const ascent = 800;
  const descent = 200;
  const leading = 0;
  const kerningPairs = 0;
  body.u16(ascent, descent, leading, ...outlines.map(() => 800));
  for (let i = 0; i < outlines.length; i++) {
    body.append(rectangle(0, 700, -800, 0));
  }

  return tag(48, body.u16(kerningPairs).finish());
}

export interface TextFieldOptions {
  width: number;
  height: number;
  font: number;
  size: number;
  colour: Colour;
  text: string;
}

/** A read-only text field in an embedded font. */
export function textField(id: number, options: TextFieldOptions): Tag {
  const hasText = 0x80;
  const isReadOnly = 0x08;
  const hasColour = 0x04;
  const hasFont = 0x01;
  const usesOutlines = 0x01;
  const hasBorder = 0x08;
  const variable = '';
  return tag(
    37,
    new Bytes()
      .u16(id)
      .append(rectangle(0, options.width * TWIPS, 0, options.height * TWIPS))
      .u8(hasText | isReadOnly | hasColour | hasFont, hasBorder | usesOutlines)
      .u16(options.font, options.size * TWIPS)
      .append(rgba(options.colour))
      .string(variable)
      .string(options.text)
      .finish(),
  );
}

// --- sound

/** Uncompressed sound, 22050 Hz, 16 bits, mono. */
export function sound(id: number, samples: number[]): Tag {
  const littleEndianPcm = 3 << 4;
  const at22050Hz = 2 << 2;
  const sixteenBits = 2;
  return tag(
    14,
    new Bytes()
      .u16(id)
      .u8(littleEndianPcm | at22050Hz | sixteenBits)
      .u32(samples.length)
      .u16(...samples)
      .finish(),
  );
}

export const startSound = (id: number): Tag => tag(15, new Bytes().u16(id).u8(0).finish());
