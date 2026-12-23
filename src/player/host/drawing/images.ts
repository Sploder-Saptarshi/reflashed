// UIImage: PNG files to pixels and back. Pixels are premultiplied RGBA in between, as CoreGraphics keeps them.

import { convertIndexedToRgb, decode, encode } from 'fast-png';
import type { HostContext, HostImports } from '../context';

interface Image {
  width: number;
  height: number;
  pixels: Uint8Array;
}

/** Null for what is not a PNG of 8 bits a channel. */
function decodePng(file: Uint8Array): Image | null {
  let png;
  try {
    png = decode(file);
  } catch {
    return null;
  }

  const isIndexed = !!png.palette;
  if (png.depth !== 8 && !isIndexed) {
    return null;
  }

  const { width, height } = png;
  const data = isIndexed ? convertIndexedToRgb(png) : png.data;
  const channels = data.length / (width * height);
  const hasAlpha = channels === 2 || channels === 4;
  const isGray = channels < 3;
  const pixels = new Uint8Array(width * height * 4);

  for (let from = 0, to = 0; to < pixels.length; from += channels, to += 4) {
    const alpha = hasAlpha ? data[from + channels - 1] : 255;
    for (let i = 0; i < 3; i++) {
      pixels[to + i] = Math.round((data[isGray ? from : from + i] * alpha) / 255);
    }

    pixels[to + 3] = alpha;
  }

  return { width, height, pixels };
}

function encodePng({ width, height, pixels }: Image): Uint8Array {
  const data = new Uint8Array(pixels.length);
  for (let at = 0; at < data.length; at += 4) {
    const alpha = pixels[at + 3];
    for (let i = 0; i < 3; i++) {
      data[at + i] = alpha ? Math.min(255, Math.round((pixels[at + i] * 255) / alpha)) : 0;
    }

    data[at + 3] = alpha;
  }

  return encode({ width, height, data, channels: 4, depth: 8 });
}

export function createImages({ memory, options }: HostContext) {
  /** Decoded, until the player takes the pixels. */
  const images = new Map<number, Image>();
  let lastId = 0;

  const imports: HostImports = {
    host_image_decode: (at: number, length: number, sizeAt: number) => {
      const image = decodePng(memory.copy(at, length));
      if (!image) {
        return 0;
      }

      images.set(++lastId, image);
      memory.int32(sizeAt, 2).set([image.width, image.height]);
      return lastId;
    },
    host_image_pixels: (id: number, out: number) => {
      memory.write(out, images.get(id)!.pixels);
      images.delete(id);
    },
    host_png_encode: (at: number, width: number, height: number, out: number) => {
      const file = encodePng({ width, height, pixels: memory.copy(at, width * height * 4) });
      const copy = memory.allocate(file);
      memory.uint32(out)[0] = copy;
      return file.length;
    },
    // CameraRoll.addBitmapData()
    host_save_image: (at: number, length: number) =>
      options.saveFile(`photo-${Date.now()}.png`, memory.copy(at, length)),
  };

  return { imports };
}
