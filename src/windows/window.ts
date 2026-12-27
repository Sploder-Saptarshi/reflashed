// A window as Windows 7's own, with 7.css. It is modal to the movie as Adobe's: the movie is covered, and a click on it
// makes the window's frame blink. The rest of the page is like another program: it gets its clicks, and the frame then
// turns inactive, as it does when the browser loses the focus.

import { Cleanup } from '../common/cleanup';
import { animateClosing, animateOpening } from './animation';
import { loadDing, type SoundSource } from './ding';
import { aeroGlass } from './glass';
import { hostId, WINDOW_ID } from './ids';
import { manageFocus } from './window-focus';
import { handleInput } from './window-input';
import { placeWindow } from './window-place';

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
  /** The frame's glass, as #rrggbb; none: Windows 7's own blue. */
  color?: string;
  /** The movie it belongs to: it opens in the middle of it, or else of the page. */
  canvas?: HTMLCanvasElement | null;
  sounds?: SoundSource;
  /** Escape or the X. */
  onCloseClicked: () => void;
}

/** Windows 7's default window colour. */
const SKY = '#74b8fc';

/** Tints the frame's glass. */
function tint(frame: HTMLElement, host: Element, color = SKY): void {
  const digits = /^#([0-9a-f]{6})$/i.exec(color)?.[1] ?? SKY.slice(1);
  const rgb = [0, 2, 4].map((at) => parseInt(digits.slice(at, at + 2), 16));
  aeroGlass(frame, host, rgb);
  if (`#${digits.toLowerCase()}` === SKY) {
    return; // the style sheet has it as measured
  }

  frame.style.setProperty('--accent', `rgba(${rgb.join(', ')}, 0.4)`);
  frame.style.setProperty('--accent-inactive', `rgba(${rgb.join(', ')}, 0.28)`);
  // where there is no glass (no backdrop-filter): 7.css's own frame in this colour
  frame.style.setProperty('--w7-w-bg', `#${digits}`);
}

export function openWindow(options: WindowOptions) {
  const { title, content, width, className = '', canvas, sounds, onCloseClicked } = options;
  const cleanup = new Cleanup();

  const container = document.createElement('div');
  container.id = WINDOW_ID;
  container.className = `win7 flash-window ${className}`.trim();
  container.innerHTML = FRAME;

  const find = (selector: string) => container.querySelector<HTMLElement>(selector)!;
  const frame = find('.window');
  const titleBar = find('.title-bar');
  frame.style.width = width ? width + 'px' : 'auto';
  tint(frame, container, options.color);
  find('.title-bar-text').textContent = title;
  find('.window-body').append(content);
  find('.is-close').addEventListener('click', onCloseClicked);

  const cover = document.createElement('div');
  cover.className = 'cover';
  cover.hidden = !canvas;
  frame.before(cover);
  if (sounds) {
    loadDing(sounds);
  }

  const { drag, center, adapt, placeCover } = placeWindow(frame, titleBar, cover, canvas);
  const { focused, showFocus } = manageFocus(container, frame, cover, canvas, cleanup);
  handleInput(container, frame, {
    focused,
    onEscape: () => {
      if (drag.isDragging) {
        drag.end(true);
      } else {
        onCloseClicked();
      }
    },
  });

  if (canvas) {
    const observer = new ResizeObserver(adapt);
    observer.observe(canvas);
    cleanup.add(() => observer.disconnect());
  }

  cleanup.listen(document, 'scroll', placeCover, true);
  cleanup.listen(window, 'resize', adapt);
  cleanup.listen(window, 'blur', () => drag.end());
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
      container.id = `${WINDOW_ID}-closing`;
      (container.getRootNode() as ShadowRoot).host.id = hostId(container.id);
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
