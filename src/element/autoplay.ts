// Whether a movie may start without a click.

/** An element narrower or lower than this, in CSS pixels, is one that nobody looks at or clicks. */
export const TINY_PX = 16;

/** Nobody looks at it or clicks it: it is there for the page's scripts. */
export function isTiny(el: Element): boolean {
  const { width, height } = el.getBoundingClientRect();
  return el.getClientRects().length > 0 && (width < TINY_PX || height < TINY_PX);
}

/** Whether the browser lets a movie that starts now be heard. */
export function canAutoplay(): boolean {
  try {
    if (navigator.userActivation?.hasBeenActive) {
      return true;
    }

    if (navigator.getAutoplayPolicy) {
      return navigator.getAutoplayPolicy('audiocontext') === 'allowed';
    }

    const context = new (window.AudioContext || window.webkitAudioContext)();
    const running = context.state === 'running';

    void context.close();
    return running;
  } catch {
    return true;
  }
}

/**
 * A movie no visitor can click (tiny, outside the page, transparent) is there for the page's scripts: it starts at
 * once, as in Flash; its sound still waits for a gesture.
 */
export function isUnclickable(el: Element): boolean {
  const rect = el.getBoundingClientRect();
  if (!el.getClientRects().length) {
    return false;
  }

  if (isTiny(el) || rect.right + scrollX <= 0 || rect.bottom + scrollY <= 0) {
    return true;
  }

  const style = getComputedStyle(el);
  if (style.pointerEvents === 'none' || style.visibility === 'hidden') {
    return true;
  }

  for (let e: Element | null = el; e; e = e.parentElement || (e.getRootNode() as ShadowRoot).host || null) {
    if (getComputedStyle(e).opacity === '0') {
      return true;
    }
  }

  return false;
}
