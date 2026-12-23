// Dragging a window by its title bar. Escape puts it back.

/** A place on the page, in CSS pixels. */
export interface Place {
  left: number;
  top: number;
}

interface Drag {
  pointerId: number;
  /** Where the pointer went down. */
  x: number;
  y: number;
  /** Where the window was. */
  from: Place;
  hasMoved: boolean;
}

interface DragOptions {
  titleBar: HTMLElement;
  getPlace: () => Place;
  moveTo: (place: Place) => void;
  /** It was let go in a new place. */
  onMoved: () => void;
}

export function makeDraggable({ titleBar, getPlace, moveTo, onMoved }: DragOptions) {
  let drag: Drag | null = null;

  const end = (putsBack = false) => {
    if (!drag) {
      return;
    }

    const { from, hasMoved, pointerId } = drag;
    drag = null;
    if (putsBack) {
      moveTo(from);
    } else if (hasMoved) {
      onMoved();
    }

    if (titleBar.hasPointerCapture(pointerId)) {
      titleBar.releasePointerCapture(pointerId);
    }
  };

  titleBar.style.touchAction = 'none';

  titleBar.addEventListener('pointerdown', (e) => {
    if (e.button || drag || (e.target as Element).closest('button')) {
      return;
    }

    drag = { pointerId: e.pointerId, x: e.clientX, y: e.clientY, from: getPlace(), hasMoved: false };
    titleBar.setPointerCapture(e.pointerId);
  });

  titleBar.addEventListener('pointermove', (e) => {
    if (drag?.pointerId !== e.pointerId) {
      return;
    }

    const { x, y, from } = drag;
    drag.hasMoved ||= e.clientX !== x || e.clientY !== y;
    if (drag.hasMoved) {
      moveTo({ left: from.left + e.clientX - x, top: from.top + e.clientY - y });
    }
  });

  titleBar.addEventListener('pointerup', (e) => {
    if (drag?.pointerId === e.pointerId) {
      end();
    }
  });
  titleBar.addEventListener('pointercancel', () => end());
  titleBar.addEventListener('lostpointercapture', () => end());

  return {
    end,
    get isDragging() {
      return !!drag;
    },
  };
}
