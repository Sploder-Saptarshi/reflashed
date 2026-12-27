// Mouse, touch and wheel. A touch is the left button, as in AIR for iOS.

import type { Cleanup } from '../../common/cleanup';
import type { FlashHost, Menu } from '../host/index';
import { MouseEventType } from '../host/page/input';
import type { Stage } from '../stage';
import type { InputMethod } from './input-method';

/** By PointerEvent.button. */
const BUTTONS: Record<number, { down: number; up: number }> = {
  0: { down: MouseEventType.LeftDown, up: MouseEventType.LeftUp },
  1: { down: MouseEventType.MiddleDown, up: MouseEventType.MiddleUp },
  2: { down: MouseEventType.RightDown, up: MouseEventType.RightUp },
};
const RIGHT_BUTTON = 2;

/** Two presses this close in time (milliseconds) and place (pixels) are a double click, as in Windows. */
const DOUBLE_CLICK_TIME = 500;
const DOUBLE_CLICK_DISTANCE = 4;
/** Where the count of clicks is in the buttons. */
const CLICKS_SHIFT = 8;

/**
 * Flash's wheel delta is in lines, 3 for a notch on Windows. By WheelEvent.deltaMode: pixels (100 for a notch in
 * Chrome), lines, pages.
 */
const LINES = [3 / 100, 1, 30];

interface PointerOptions {
  host: FlashHost;
  canvas: HTMLCanvasElement;
  stage: Stage;
  inputMethod: InputMethod;
  /** The wheel scrolls the page too. */
  scrollsPage: boolean;
  /** The movie then runs on, but gets no mouse events. */
  isMenuOpen: () => boolean;
  /** None: no context menu. */
  showMenu?: (menu: Menu, x: number, y: number) => void;
}

/** Counts clicks up to three. */
function createClickCounter() {
  let last: { button: number; time: number; x: number; y: number } | null = null;
  let count = 1;

  return {
    get count() {
      return count;
    },
    press: ({ button, timeStamp: time, clientX: x, clientY: y }: PointerEvent) => {
      const isRepeated =
        last?.button === button &&
        time - last.time < DOUBLE_CLICK_TIME &&
        Math.abs(x - last.x) <= DOUBLE_CLICK_DISTANCE &&
        Math.abs(y - last.y) <= DOUBLE_CLICK_DISTANCE;

      count = isRepeated ? (count % 3) + 1 : 1;
      last = { button, time, x, y };
    },
  };
}

export function listenToPointer(
  { host, canvas, stage, inputMethod, scrollsPage, isMenuOpen, showMenu }: PointerOptions,
  cleanup: Cleanup,
): void {
  const { input } = host;
  const clicks = createClickCounter();
  const pressed = new Set<number>();
  let isOver = false;
  let lastMove: PointerEvent | null = null;

  // The movie hears once that the mouse left (Event.MOUSE_LEAVE), also in the middle of a drag, whose moves go on out
  // there. A lifted finger does not leave.
  const leave = (e: PointerEvent) => {
    if (isOver && e.pointerType !== 'touch') {
      isOver = false;
      input.mouse(MouseEventType.Leave, 0, 0, 0);
    }
  };

  cleanup.listen(canvas, 'pointerdown', (e) => {
    const button = BUTTONS[e.button];
    if (!button || isMenuOpen()) {
      return;
    }

    const { x, y } = stage.locate(e);
    const { clientX, clientY } = e;
    const onMenu = (menu: Menu | null) => {
      if (menu) {
        showMenu!(menu, clientX, clientY);
      }
    };

    pressed.add(e.button);
    clicks.press(e);
    canvas.setPointerCapture(e.pointerId);

    input.mouse(MouseEventType.Move, x, y, e.buttons);
    input.mouse(
      button.down,
      x,
      y,
      e.buttons | (clicks.count << CLICKS_SHIFT),
      e.button === RIGHT_BUTTON && showMenu ? onMenu : undefined,
    );

    inputMethod.moveTo(clientX, clientY);
    inputMethod.focus();
    e.preventDefault();
  });

  cleanup.listen(canvas, 'pointermove', (e) => {
    if (isMenuOpen()) {
      return;
    }

    lastMove = e;
    const { x, y, isInside } = stage.locate(e);
    input.mouse(MouseEventType.Move, x, y, e.buttons);
    if (isInside) {
      isOver = true;
    } else {
      leave(e);
    }
  });

  cleanup.listen(canvas, 'pointerleave', (e) => {
    if (!isMenuOpen()) {
      leave(e);
    }
  });

  // also while the menu is open, for what was already down
  cleanup.listen(canvas, 'pointerup', (e) => {
    if (!pressed.delete(e.button)) {
      return;
    }

    const { x, y } = stage.locate(e);
    input.mouse(BUTTONS[e.button].up, x, y, e.buttons | (clicks.count << CLICKS_SHIFT));
    e.preventDefault();
  });

  let lines = 0;

  const onWheel = (e: WheelEvent) => {
    if (!scrollsPage) {
      e.preventDefault();
    }

    if (isMenuOpen()) {
      return;
    }

    lines -= e.deltaY * LINES[e.deltaMode];
    const whole = Math.trunc(lines);
    if (whole) {
      // an event that a script made often says no place: then the mouse is where it was
      const { x, y } = stage.locate(e.isTrusted || e.clientX || e.clientY ? e : (lastMove ?? e));
      lines -= whole;
      input.mouse(MouseEventType.Move, x, y, e.buttons);
      input.mouse(MouseEventType.Wheel, x, y, whole);
    }
  };

  cleanup.listen(canvas, 'wheel', onWheel, { passive: false });

  // nothing of the browser's own: its menu, selecting the page's text by a drag, scrolling by touch
  cleanup.listen(canvas, 'contextmenu', (e) => e.preventDefault());
  cleanup.listen(canvas, 'mousedown', (e) => e.preventDefault());
  canvas.style.setProperty('-webkit-user-select', 'none');
  canvas.style.userSelect = 'none';
  canvas.style.touchAction = 'none';
  canvas.tabIndex = 0;
}
