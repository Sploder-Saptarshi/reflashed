// The focus of a window: its frame looks active while it has it, and blinks when the movie under it is clicked.

import type { Cleanup } from '../common/cleanup';
import { playDing } from './ding';
import { layer } from './layer';

const BLINK_INTERVAL = 70;
const BLINKS = 6;

/** `cover` lies over the movie, `canvas`. */
export function manageFocus(
  container: HTMLElement,
  frame: HTMLElement,
  cover: HTMLElement,
  canvas: HTMLCanvasElement | null | undefined,
  cleanup: Cleanup,
) {
  const shadow = layer(container);
  /** What had the focus in the window, for when it comes back. */
  let lastFocused: HTMLElement = frame;
  let blinkTimer = 0;

  const focused = () => shadow.activeElement as HTMLElement | null;

  const showFocus = () => {
    if (!blinkTimer) {
      frame.classList.toggle('active', !!focused() && document.hasFocus());
    }
  };

  const activate = () => {
    if (!focused()) {
      (lastFocused.isConnected ? lastFocused : frame).focus({ preventScroll: true });
    }

    showFocus();
  };

  const blink = () => {
    let count = 0;
    blinkTimer ||= window.setInterval(() => {
      frame.classList.toggle('active', count % 2 === 1);
      if (++count === BLINKS) {
        clearInterval(blinkTimer);
        blinkTimer = 0;
        showFocus();
      }
    }, BLINK_INTERVAL);
  };

  cover.addEventListener('pointerdown', (e) => {
    e.preventDefault();
    activate();
    void playDing();
    blink();
  });

  frame.addEventListener('pointerdown', activate);
  container.addEventListener('focusin', (e) => {
    lastFocused = e.target as HTMLElement;
    showFocus();
  });

  const isInside = (e: Event) => e.composedPath().includes(container);
  const root = canvas?.getRootNode();
  const isMovie = (target: EventTarget | null) =>
    !!canvas && (target === canvas || (root instanceof ShadowRoot && target === root.host));

  // also where the click itself moves no focus
  const onPagePointerDown = (e: Event) => {
    if (!isInside(e)) {
      focused()?.blur();
      showFocus();
    }
  };

  const onPageFocusIn = (e: Event) => {
    if (isInside(e)) {
      return;
    }

    // the movie cannot have the focus now
    if (isMovie(e.target)) {
      activate();
    }

    showFocus();
  };

  // what gets the focus next is known a moment later
  const showFocusSoon = () => setTimeout(showFocus);

  cleanup.listen(document, 'pointerdown', onPagePointerDown, true);
  cleanup.listen(document, 'focusin', onPageFocusIn, true);
  cleanup.listen(document, 'focusout', showFocusSoon, true);
  cleanup.listen(window, 'focus', showFocus);
  cleanup.listen(window, 'blur', showFocusSoon);
  cleanup.add(() => clearInterval(blinkTimer));

  return { focused, showFocus };
}
