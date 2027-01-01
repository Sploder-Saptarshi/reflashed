// Device fonts and their glyphs, for the text the player draws with CoreGraphics.

import { createGlyphs } from '../../text/glyphs';
import { lineMetrics } from '../../text/truetype';
import type { HostContext, HostImports } from '../context';

export function createText({ memory, options }: HostContext) {
  const { fontTables, textWidth } = options;
  const glyphs = createGlyphs(fontTables);

  const imports: HostImports = {
    host_text_width: (font: number, size: number, text: number) =>
      textWidth(memory.string(font), size, memory.string(text)),
    // ascent, descent and line height; the player cuts off what is after the point
    host_font_metrics: (font: number, size: number, out: number) => {
      const [ascent, descent] = lineMetrics(fontTables(memory.string(font)), size) ?? [
        size * 0.93,
        size * 0.24,
      ];
      memory.float32(out, 3).set([ascent, descent, ascent + descent]);
    },

    // the font's TrueType tables
    host_font_tags: (font: number, out: number, max: number) => {
      const tags = [...fontTables(memory.string(font)).keys()].slice(0, max);
      memory.uint32(out, tags.length).set(tags);
      return tags.length;
    },
    host_font_table: (font: number, tag: number, out: number) => {
      const table = fontTables(memory.string(font)).get(tag >>> 0);
      if (!table) {
        return 0;
      }

      const copy = memory.allocate(table);
      memory.uint32(out)[0] = copy;
      return table.length;
    },

    host_glyphs: (
      font: number,
      size: number,
      ids: number,
      positions: number,
      count: number,
      matrix: number,
      red: number,
      green: number,
      blue: number,
      alpha: number,
      pixels: number,
      width: number,
      height: number,
      stride: number,
    ) =>
      glyphs.draw(
        {
          font: memory.string(font),
          size,
          ids: memory.uint16(ids, count).slice(),
          positions: memory.float32(positions, 2 * count).slice(),
          matrix: [...memory.float32(matrix, 4)] as [number, number, number, number],
        },
        [red, green, blue, alpha],
        { bytes: memory.bytes, start: pixels, width, height, stride },
      ),
  };

  return { imports };
}
