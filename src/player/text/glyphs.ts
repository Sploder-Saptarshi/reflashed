// Draws glyphs into a CoreGraphics bitmap context (CGContextShowGlyphs, apple/CoreGraphics/CGContext.m). AIR's classic
// text engine lays device text out itself, from the font's tables, and hands Quartz glyph ids and positions. A 2D
// canvas fills the outlines, or writes the characters with an installed font, and the result is blended into the context's pixels.
//
// "Coverage" is how much of each pixel the glyphs cover, 0 to 255.

import type { FontTables } from './fonts';
import type { SystemText } from './system-fonts';
import { type TableMap, TrueTypeFont } from './truetype';

/** Glyphs of a font, and where they go. */
export interface GlyphRun {
  font: string;
  size: number;
  ids: Uint16Array;
  /** x and y in the target's pixels, from the top left. */
  positions: Float32Array;
  /** The text matrix, y upwards. */
  matrix: [number, number, number, number];
}

/** 0 to 1. */
type Color = [red: number, green: number, blue: number, alpha: number];

/** Pixels as RGBA with premultiplied alpha, the top row first. */
interface Target {
  bytes: Uint8Array;
  start: number;
  width: number;
  height: number;
  stride: number;
}

/** Part of the target. */
interface Box {
  x: number;
  y: number;
  width: number;
  height: number;
}

/** The coverage of one glyph at one place within a pixel. */
interface GlyphImage extends Box {
  /** null: nothing to see. x and y count from the pixel of the glyph's origin. */
  coverage: Uint8Array | null;
}

interface MissingGlyph {
  id: number;
  offsetX: number;
  offsetY: number;
  image: GlyphImage;
}

/** Outlines stay within this distance of the origin, in ems. */
const REACH = 1.3;
/** Bigger glyphs (in pixels) are drawn straight to their places: too many bytes to keep. */
const MAX_KEPT_REACH = 100;
const MAX_KEPT_BYTES = 6e6;
/** What a kept image costs besides its bytes. */
const IMAGE_OVERHEAD = 100;
/** Places within a pixel that count as different, in each direction. */
const SUBPIXELS = 4096;

/** Size of the canvas that new glyphs are drawn on, in cells. */
const SHEET_WIDTH = 1024;
const SHEET_ROWS = 8;

const fraction = (value: number) => value - Math.floor(value);

/** (Firefox before 105 has no OffscreenCanvas.) */
function createContext(width: number, height: number): CanvasRenderingContext2D {
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  return canvas.getContext('2d', { willReadFrequently: true })!;
}

interface Font {
  outlines: TrueTypeFont;
  text?: SystemText;
}

/** Scripts whose letters change with their neighbours: Hebrew to Sinhala (but Thai and Lao), Myanmar and Khmer. */
const SHAPED = /[\u0590-\u0dff\u1000-\u109f\u1780-\u17ff\ufb1d-\ufdff\ufe70-\ufefc]/;
/** Right-to-left letters, and Latin ones: with either, Flash Player on Windows hands a line to the system whole. */
const WHOLE = /[\u0590-\u08ff\ufb1d-\ufdff\ufe70-\ufefcA-Za-z]/;

interface Piece {
  id: number;
  /** In place of the glyph: letters that the system shapes and orders together. */
  word?: string;
  x: number;
  y: number;
}

/**
 * The run's glyphs. Text with shaped letters goes in the pieces that Flash Player on Windows gives to `ExtTextOut`, each
 * at its first glyph's place: the whole of it, or else word by word (after a space or a hyphen).
 */
function piecesOf({ text }: Font, { ids, positions }: GlyphRun): Piece[] {
  const pieces: Piece[] = [...ids].map((id, i) => ({ id, x: positions[2 * i], y: positions[2 * i + 1] }));
  const chars = text ? pieces.map(({ id }) => text.charOf(id) ?? '') : [];
  const all = chars.join('');
  if (!SHAPED.test(all) || chars.includes('')) {
    return pieces;
  }

  const isWhole = WHOLE.test(all);
  const words: Piece[] = [];
  pieces.forEach((piece, i) => {
    const last = words.at(-1);
    if (last && last.y === piece.y && (isWhole || !/[ -]$/.test(last.word!))) {
      last.word += chars[i];
    } else {
      words.push({ ...piece, word: chars[i] });
    }
  });

  return words;
}

export function createGlyphs(fontTables: FontTables) {
  const fonts = new WeakMap<TableMap, Font | null>();

  const getFont = (name: string): Font | null => {
    const tables = fontTables(name);
    let font = fonts.get(tables);
    if (font === undefined) {
      const outlines = TrueTypeFont.from(tables);
      font = outlines && { outlines, text: fontTables.textOf(tables) };
      fonts.set(tables, font);
    }

    return font;
  };

  let canvas = createContext(64, 64);

  /** The canvas, empty and at least this big. */
  const clearCanvas = (width: number, height: number) => {
    const old = canvas.canvas;
    if (old.width < width || old.height < height) {
      canvas = createContext(Math.max(width, old.width), Math.max(height, old.height));
    }

    canvas.setTransform(1, 0, 0, 1, 0, 0);
    canvas.clearRect(0, 0, width, height);
    canvas.fillStyle = '#fff';
  };

  const fillGlyph = (
    { outlines, text }: Font,
    run: GlyphRun,
    id: number,
    x: number,
    y: number,
    word?: string,
  ) => {
    const [a, b, c, d] = run.matrix;
    const char = word ?? (text?.isShapedOnly ? null : text?.charOf(id));
    if (char) {
      // at its own size, for the system's hinting
      canvas.setTransform(a, -b, -c, d, x, y);
      canvas.font = text!.font(run.size);
      // a mark goes on a space, not on a dotted circle
      const base = /^\p{M}$/u.test(char) ? '\u00a0' : '';
      canvas.fillText(base + char, base ? -canvas.measureText(base).width : 0, 0);
      return;
    }

    const path = outlines.getPath(id);
    if (path) {
      const scale = run.size / outlines.unitsPerEm;
      canvas.setTransform(a * scale, -b * scale, c * scale, -d * scale, x, y);
      canvas.fill(path, 'nonzero');
    }
  };

  // ---- small glyphs: their coverage is kept, so that text drawn again costs only the blending

  /** By font, size and matrix; then by glyph and place within the pixel. */
  const kept = new Map<string, Map<number, GlyphImage>>();
  let keptBytes = 0;

  const getKept = ({ font, size, matrix }: GlyphRun): Map<number, GlyphImage> => {
    if (keptBytes > MAX_KEPT_BYTES) {
      kept.clear();
      keptBytes = 0;
    }

    const key = [font, size, ...matrix].join('|');
    let images = kept.get(key);
    if (!images) {
      images = new Map();
      kept.set(key, images);
    }

    return images;
  };

  /** Cuts a glyph out of the canvas's pixels: the box around what is not empty. */
  const cutOut = (image: GlyphImage, sheet: ImageData, left: number, top: number, cell: number) => {
    const alphaAt = (x: number, y: number) => ((top + y) * sheet.width + left + x) * 4 + 3;
    let [minX, minY, maxX, maxY] = [cell, cell, -1, -1];

    for (let y = 0; y < cell; y++) {
      for (let x = 0, at = alphaAt(0, y); x < cell; x++, at += 4) {
        if (sheet.data[at]) {
          minX = Math.min(minX, x);
          maxX = Math.max(maxX, x);
          minY = Math.min(minY, y);
          maxY = y;
        }
      }
    }

    keptBytes += IMAGE_OVERHEAD;
    if (maxX < 0) {
      return;
    }

    const width = maxX - minX + 1;
    const height = maxY - minY + 1;
    const coverage = new Uint8Array(width * height);
    for (let y = 0, i = 0; y < height; y++) {
      for (let x = 0, at = alphaAt(minX, minY + y); x < width; x++, at += 4) {
        coverage[i++] = sheet.data[at];
      }
    }

    keptBytes += coverage.length;
    Object.assign(image, { x: minX - cell / 2, y: minY - cell / 2, width, height, coverage });
  };

  /** Draws glyphs in cells of a sheet, their origins in the middle. */
  const drawImages = (font: Font, run: GlyphRun, missing: MissingGlyph[], reach: number) => {
    const half = Math.ceil(reach) + 1;
    const cell = 2 * half;
    const columns = Math.max(1, Math.floor(SHEET_WIDTH / cell));
    const perSheet = columns * SHEET_ROWS;

    for (let start = 0; start < missing.length; start += perSheet) {
      const glyphs = missing.slice(start, start + perSheet);
      const width = Math.min(glyphs.length, columns) * cell;
      const height = Math.ceil(glyphs.length / columns) * cell;
      const place = (i: number) => [(i % columns) * cell, Math.floor(i / columns) * cell];

      clearCanvas(width, height);
      glyphs.forEach(({ id, offsetX, offsetY }, i) => {
        const [left, top] = place(i);
        fillGlyph(font, run, id, left + half + offsetX, top + half + offsetY);
      });

      const sheet = canvas.getImageData(0, 0, width, height);
      glyphs.forEach(({ image }, i) => {
        const [left, top] = place(i);
        cutOut(image, sheet, left, top, cell);
      });
    }
  };

  const getImages = (font: Font, run: GlyphRun, reach: number): GlyphImage[] => {
    const images = getKept(run);
    const missing: MissingGlyph[] = [];
    const found = [...run.ids].map((id, i) => {
      const offsetX = fraction(run.positions[2 * i]);
      const offsetY = fraction(run.positions[2 * i + 1]);
      const key =
        (id * SUBPIXELS + Math.floor(offsetX * SUBPIXELS)) * SUBPIXELS + Math.floor(offsetY * SUBPIXELS);

      let image = images.get(key);
      if (!image) {
        image = { x: 0, y: 0, width: 0, height: 0, coverage: null };
        images.set(key, image);
        missing.push({ id, offsetX, offsetY, image });
      }

      return image;
    });

    drawImages(font, run, missing, reach);
    return found;
  };

  /** Adds a glyph to a run's coverage. */
  const addImage = (total: Uint8Array, box: Box, image: GlyphImage, x: number, y: number) => {
    const { coverage, width } = image;
    const left = Math.max(0, -x);
    const right = Math.min(width, box.width - x);
    const bottom = Math.min(image.height, box.height - y);

    for (let row = Math.max(0, -y); row < bottom; row++) {
      let from = row * width + left;
      let to = (y + row) * box.width + x + left;
      for (let column = left; column < right; column++, from++, to++) {
        const added = coverage![from];
        const before = total[to];
        if (added) {
          total[to] = before ? added + Math.floor((before * (255 - added) + 127) / 255) : added;
        }
      }
    }
  };

  let total = new Uint8Array(0);

  /** The glyphs can overlap: first the coverage of them all, and the color once. */
  const drawSmall = (font: Font, run: GlyphRun, color: Color, target: Target, reach: number) => {
    const placed = getImages(font, run, reach)
      .map((image, i) => ({
        image,
        x: Math.floor(run.positions[2 * i]) + image.x,
        y: Math.floor(run.positions[2 * i + 1]) + image.y,
      }))
      .filter(({ image }) => image.coverage);

    const box = clip(
      target,
      Math.min(...placed.map(({ x }) => x)),
      Math.min(...placed.map(({ y }) => y)),
      Math.max(0, ...placed.map(({ x, image }) => x + image.width)),
      Math.max(0, ...placed.map(({ y, image }) => y + image.height)),
    );
    if (!box) {
      return;
    }

    const size = box.width * box.height;
    if (total.length < size) {
      total = new Uint8Array(size);
    } else {
      total.fill(0, 0, size);
    }

    placed.forEach(({ image, x, y }) => addImage(total, box, image, x - box.x, y - box.y));
    blend(target, box, total, color);
  };

  // ---- big ones

  const drawBig = (font: Font, run: GlyphRun, color: Color, target: Target, reach: number) => {
    const xs = run.positions.filter((_, i) => i % 2 === 0);
    const ys = run.positions.filter((_, i) => i % 2 === 1);
    const box = clip(
      target,
      Math.floor(Math.min(...xs) - reach),
      Math.floor(Math.min(...ys) - reach),
      Math.ceil(Math.max(...xs) + reach),
      Math.ceil(Math.max(...ys) + reach),
    );
    if (!box) {
      return;
    }

    clearCanvas(box.width, box.height);
    piecesOf(font, run).forEach(({ id, word, x, y }) => fillGlyph(font, run, id, x - box.x, y - box.y, word));

    const { data } = canvas.getImageData(0, 0, box.width, box.height);
    const coverage = new Uint8Array(box.width * box.height);
    for (let i = 0; i < coverage.length; i++) {
      coverage[i] = data[4 * i + 3];
    }

    blend(target, box, coverage, color);
  };

  return {
    draw: (run: GlyphRun, color: Color, target: Target): void => {
      const font = getFont(run.font);
      if (!font || !run.ids.length) {
        return;
      }

      const [a, b, c, d] = run.matrix;
      const reach = REACH * run.size * Math.max(Math.hypot(a, b), Math.hypot(c, d));
      // shaped letters are not kept one by one
      const isShaped = !!font.text && piecesOf(font, run).some(({ word }) => word);
      const draw = reach <= MAX_KEPT_REACH && !isShaped ? drawSmall : drawBig;
      draw(font, run, color, target, reach);
    },
  };
}

/** The part of a box that is on the target; null when nothing is. */
function clip(target: Target, left: number, top: number, right: number, bottom: number): Box | null {
  const x = Math.max(0, left);
  const y = Math.max(0, top);
  const width = Math.min(target.width, right) - x;
  const height = Math.min(target.height, bottom) - y;

  return width > 0 && height > 0 ? { x, y, width, height } : null;
}

/** Puts a color over the pixels, as far as they are covered. */
function blend(target: Target, box: Box, coverage: Uint8Array, [red, green, blue, alpha]: Color): void {
  const { bytes } = target;
  const [fullRed, fullGreen, fullBlue] = [red, green, blue].map((value) => value * alpha * 255);

  for (let y = 0, i = 0; y < box.height; y++) {
    let at = target.start + (box.y + y) * target.stride + box.x * 4;
    for (let x = 0; x < box.width; x++, i++, at += 4) {
      if (!coverage[i]) {
        continue;
      }

      const covered = coverage[i] / 255;
      const opacity = alpha * covered;
      const rest = 1 - opacity;

      bytes[at] = fullRed * covered + bytes[at] * rest + 0.5;
      bytes[at + 1] = fullGreen * covered + bytes[at + 1] * rest + 0.5;
      bytes[at + 2] = fullBlue * covered + bytes[at + 2] * rest + 0.5;
      bytes[at + 3] = opacity * 255 + bytes[at + 3] * rest + 0.5;
    }
  }
}
