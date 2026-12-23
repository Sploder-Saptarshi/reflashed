// A window as Windows 7's own, with 7.css. It is modal to the movie as Adobe's: the movie is covered, and a click on it
// makes the window's frame blink. The rest of the page is like another program: it gets its clicks, and the frame then
// turns inactive, as it does when the browser loses the focus.

import { Cleanup } from '../common/cleanup';
import { animateClosing, animateOpening } from './animation';
import { loadDing, playDing, type SoundSource } from './ding';
import { layer } from './layer';
import { makeDraggable, type Place } from './window-drag';

/** Pixels of the title bar that stay on the page, wherever the window is dragged. */
const VISIBLE_WIDTH = 120;
const VISIBLE_HEIGHT = 24;

const BLINK_INTERVAL = 70;
const BLINKS = 6;

const FRAME = `<div class="window active" tabindex="-1">
<div class="title-bar">
<div class="title-bar-text"></div>
<div class="title-bar-controls"><button aria-label="Close" class="is-close"></button></div>
</div>
<div class="window-body has-space"></div>
</div>`;

export interface WindowOptions {
  title: string;
  content: HTMLElement;
  /** In pixels; none: the content's. */
  width?: number;
  /** For the style sheet. */
  className?: string;
  /** The movie it belongs to: it opens in the middle of it, or else of the page. */
  canvas?: HTMLCanvasElement | null;
  sounds?: SoundSource;
  /** Escape or the X. */
  onCloseClicked: () => void;
}

const clamp = (value: number, low: number, high: number) => Math.max(low, Math.min(high, value));
const isEditable = (target: EventTarget | null) =>
  target instanceof Element && !!target.closest('input, textarea, select');

export function openWindow(options: WindowOptions) {
  const { title, content, width, className = '', canvas, sounds, onCloseClicked } = options;
  const cleanup = new Cleanup();

  const container = document.createElement('div');
  container.id = 'flash-settings';
  container.className = `win7 flash-window ${className}`.trim();
  container.innerHTML = FRAME;

  const find = (selector: string) => container.querySelector<HTMLElement>(selector)!;
  const frame = find('.window');
  const titleBar = find('.title-bar');
  frame.style.width = width ? width + 'px' : 'auto';
  find('.title-bar-text').textContent = title;
  find('.window-body').append(content);
  find('.is-close').addEventListener('click', onCloseClicked);

  // ---- its place: the middle of the movie until it is dragged

  let chosenPlace: Place | null = null;

  const getPlace = (): Place => ({
    left: parseFloat(frame.style.left),
    top: parseFloat(frame.style.top),
  });

  const setPlace = ({ left, top }: Place) => {
    frame.style.left = left + 'px';
    frame.style.top = top + 'px';
    // the reflections in the glass stay where they are on the screen
    frame.style.setProperty('--shine-x', -left + 'px');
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

  // ---- the movie under it

  const cover = document.createElement('div');
  cover.className = 'cover';
  cover.hidden = !canvas;
  frame.before(cover);
  if (sounds) {
    loadDing(sounds);
  }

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

  // ---- the focus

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
  cleanup.listen(document, 'scroll', placeCover, true);
  cleanup.listen(window, 'focus', showFocus);
  cleanup.listen(window, 'blur', () => {
    drag.end();
    showFocusSoon();
  });
  cleanup.add(() => clearInterval(blinkTimer));

  // ---- mouse and keyboard as in Windows: only what can be edited has text to select

  container.addEventListener('mousedown', (e) => {
    // the focus stays where it is
    if (!isEditable(e.target) && !(e.target as Element).closest('button, label, a')) {
      e.preventDefault();
    }
  });
  container.addEventListener('selectstart', (e) => {
    if (!isEditable(e.target)) {
      e.preventDefault();
    }
  });
  container.addEventListener('dragstart', (e) => e.preventDefault());
  container.addEventListener('contextmenu', (e) => e.preventDefault());

  /** Tab goes round in the window. */
  const keepTabInside = (e: KeyboardEvent) => {
    const controls = frame.querySelectorAll<HTMLElement>('button:not(.is-close), input, select, a[href]');
    const usable = [...controls].filter((control) => control.offsetParent && !control.matches(':disabled'));
    if (!usable.length) {
      return;
    }

    const at = usable.indexOf(focused()!);
    const isAtEnd = e.shiftKey ? at <= 0 : at === usable.length - 1;
    if (isAtEnd) {
      e.preventDefault();
      usable[e.shiftKey ? usable.length - 1 : 0].focus();
    }
  };

  const onKeyDown = (e: KeyboardEvent) => {
    if (e.key === 'Escape') {
      e.preventDefault();
      if (drag.isDragging) {
        drag.end(true);
      } else {
        onCloseClicked();
      }
    } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'a' && !isEditable(e.target)) {
      // would select the page
      e.preventDefault();
    } else if (e.key === 'Tab') {
      keepTabInside(e);
    }
  };

  container.addEventListener('keydown', onKeyDown);
  // the page gets none of the keys
  for (const type of ['keydown', 'keyup', 'keypress']) {
    container.addEventListener(type, (e) => e.stopPropagation());
  }

  // ---- open

  if (canvas) {
    const observer = new ResizeObserver(adapt);
    observer.observe(canvas);
    cleanup.add(() => observer.disconnect());
  }

  cleanup.listen(window, 'resize', adapt);
  frame.focus({ preventScroll: true });
  placeCover();
  center();
  showFocus();
  animateOpening(frame);

  return {
    center,
    /** Returns whether it had the focus. */
    close: (): boolean => {
      const hadFocus = !!focused();
      cleanup.run();
      cover.remove();

      // it fades, out of the way of a new one
      container.id = 'flash-settings-closing';
      shadow.host.id = container.id + '-host';
      container.style.pointerEvents = frame.style.pointerEvents = 'none';

      const animation = animateClosing(frame);
      if (animation) {
        animation.onfinish = animation.oncancel = () => container.remove();
      } else {
        container.remove();
      }

      return hadFocus;
    },
  };
}
