// Where a window is: in the middle of its movie, or of the page, until it is dragged.

import { makeDraggable, type Place } from './window-drag';

/** Pixels of the title bar that stay on the page, wherever the window is dragged. */
const VISIBLE_WIDTH = 120;
const VISIBLE_HEIGHT = 24;

const clamp = (value: number, low: number, high: number) => Math.max(low, Math.min(high, value));

/** `cover` is kept over the movie. */
export function placeWindow(
  frame: HTMLElement,
  titleBar: HTMLElement,
  cover: HTMLElement,
  canvas?: HTMLCanvasElement | null,
) {
  let chosenPlace: Place | null = null;

  const getPlace = (): Place => ({
    left: parseFloat(frame.style.left),
    top: parseFloat(frame.style.top),
  });

  const setPlace = ({ left, top }: Place) => {
    frame.style.left = left + 'px';
    frame.style.top = top + 'px';
    // as Windows 7 has them, the reflections in the glass stay on the screen, except that they follow the window
    // sideways by an eighth of how far its middle is from the screen's
    const shift = (left + frame.offsetWidth / 2 - innerWidth / 2) / 8;
    frame.style.setProperty('--shine-x', shift - left + 'px');
    frame.style.setProperty('--shine-y', -top + 'px');
  };

  const moveTo = ({ left, top }: Place) => {
    setPlace({
      left: Math.round(clamp(left, VISIBLE_WIDTH - frame.offsetWidth, innerWidth - VISIBLE_WIDTH)),
      top: Math.round(clamp(top, 0, innerHeight - VISIBLE_HEIGHT)),
    });
  };

  const center = () => {
    const area = canvas?.getBoundingClientRect() ?? new DOMRect(0, 0, innerWidth, innerHeight);
    const { offsetWidth, offsetHeight } = frame;
    setPlace({
      left: Math.max(0, Math.min(innerWidth - offsetWidth, area.left + (area.width - offsetWidth) / 2)),
      top: Math.max(0, Math.min(innerHeight - offsetHeight, area.top + (area.height - offsetHeight) / 2)),
    });
  };

  const drag = makeDraggable({
    titleBar,
    getPlace,
    moveTo,
    onMoved: () => {
      chosenPlace = getPlace();
    },
  });

  const placeCover = () => {
    if (canvas) {
      const { left, top, width, height } = canvas.getBoundingClientRect();
      Object.assign(cover.style, {
        left: left + 'px',
        top: top + 'px',
        width: width + 'px',
        height: height + 'px',
      });
    }
  };

  // a smaller page pushes the window in, a larger one gives it its place back
  const adapt = () => {
    placeCover();
    if (drag.isDragging) {
      return;
    }

    if (chosenPlace) {
      moveTo(chosenPlace);
    } else {
      center();
    }
  };

  return { drag, center, adapt, placeCover };
}
