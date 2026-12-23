// The canvas's size and place. The movie works in the pixels of its drawing buffer: on a display with a device pixel ratio
// above 1 the stage has its full size in pixels and draws sharp, as AIR's "high" resolution does.

import type { PlayerOptions } from './options';

export function createStage(canvas: HTMLCanvasElement, options: PlayerOptions) {
  const scale = options.dpr || window.devicePixelRatio || 1;
  let isCanvasFullScreen = false;

  const place = (): [width: number, height: number, scale: number] => {
    const [width, height] = isCanvasFullScreen ? [innerWidth, innerHeight] : options.size();
    canvas.style.width = width + 'px';
    canvas.style.height = height + 'px';
    return [width, height, scale];
  };

  // The drawing buffer gets its size once. The player then draws into a buffer of its own that follows the stage;
  // setting canvas.width again would clear the screen until the next frame.
  const initialSize = place();
  canvas.width = Math.round(initialSize[0] * scale);
  canvas.height = Math.round(initialSize[1] * scale);

  return {
    scale,
    initialSize,
    /** Gives the canvas the stage's size as it is now. */
    place,
    /** The canvas itself, not an element around it, is in full screen. */
    setCanvasFullScreen: (on: boolean) => {
      isCanvasFullScreen = on;
    },
    /** A mouse event's place in the movie's pixels, and whether that is on the stage. */
    locate: (event: MouseEvent) => {
      const box = canvas.getBoundingClientRect();
      const [width, height] = options.size().map((size) => size * scale);
      const x = ((event.clientX - box.left) * width) / box.width;
      const y = ((event.clientY - box.top) * height) / box.height;

      return { x, y, isInside: x >= 0 && y >= 0 && x < width && y < height };
    },
  };
}

export type Stage = ReturnType<typeof createStage>;
