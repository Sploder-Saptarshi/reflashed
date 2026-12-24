// The mouse cursor (platform/page/cursor.c), and the movie's own ones (Mouse.registerCursor, movie_cursors.c).

import type { HostContext, HostImports } from '../context';

/** WindowCursorType to CSS. */
const CURSORS: Record<number, string> = { 0: 'none', 2: 'pointer', 3: 'grab', 4: 'text' };
const FIRST_OWN = 100;
const MAX_FRAME_RATE = 60;

interface OwnCursor {
  /** CSS cursors, one for each picture. */
  frames: string[];
  fps: number;
}

export function createCursor({ memory, options: { canvas } }: HostContext) {
  const own = new Map<number, OwnCursor>();
  let animation: ReturnType<typeof setInterval> | undefined;

  const imports: HostImports = {
    host_cursor: (type: number) => {
      clearInterval(animation);

      const cursor = own.get(type - FIRST_OWN);
      const show = (css: string | undefined) => {
        canvas.style.cursor = css || CURSORS[type] || 'default';
      };

      show(cursor?.frames[0]);
      if (cursor && cursor.frames.length > 1 && cursor.fps > 0) {
        const { frames, fps } = cursor;
        let frame = 0;
        animation = setInterval(
          () => {
            frame = (frame + 1) % frames.length;
            show(frames[frame]);
          },
          1000 / Math.min(fps, MAX_FRAME_RATE),
        );
      }
    },

    // one picture of the movie's cursor `id`, straight ARGB
    host_cursor_image: (
      id: number,
      frame: number,
      _frames: number,
      width: number,
      height: number,
      at: number,
      hotX: number,
      hotY: number,
      fps: number,
    ) => {
      if (!frame || !own.has(id)) {
        own.set(id, { frames: [], fps });
      }

      const picture = document.createElement('canvas');
      picture.width = width;
      picture.height = height;

      const context = picture.getContext('2d')!;
      const image = context.createImageData(width, height);
      const { bytes } = memory;
      for (let i = 0; i < image.data.length; i += 4) {
        image.data[i] = bytes[at + i + 2];
        image.data[i + 1] = bytes[at + i + 1];
        image.data[i + 2] = bytes[at + i];
        image.data[i + 3] = bytes[at + i + 3];
      }

      context.putImageData(image, 0, 0);

      const x = Math.max(0, Math.min(width - 1, hotX));
      const y = Math.max(0, Math.min(height - 1, hotY));
      own.get(id)!.frames[frame] = `url(${picture.toDataURL()}) ${x} ${y}, default`;
    },
  };

  return { imports, close: () => clearInterval(animation) };
}
