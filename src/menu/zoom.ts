// The browser's zoom, for the context menu: a native menu keeps its physical size at any page zoom.
//
// Page zoom changes devicePixelRatio exactly like a HiDPI screen does, so that alone cannot tell them apart. Two
// ways, the first that answers wins:
//
// 1. Chromium: outerWidth is in unzoomed window pixels and innerWidth in CSS pixels, so their ratio is the page zoom.
//    Trusted only when it is one of the browser's zoom steps (3 % either way) and devicePixelRatio / zoom is a
//    plausible screen scale: docked developer tools, side panels and popups give other values and are ignored. Works
//    when the page was loaded already zoomed.
// 2. Otherwise (Firefox: outerWidth is zoomed too, so the ratio is always about 1) the zoom is devicePixelRatio over
//    the one seen when this script loaded: zoom changes made while the page is open. A page loaded at 200 % is taken
//    as 100 %; moving the window to a screen with another scale looks like a zoom change.
//
// `?menuzoom=N` overrides it (1: no scaling). Not handled: CSS `zoom` on html or body, pinch zoom, the zoom of a
// parent frame.

const ZOOM_STEPS = [0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5];
const SCREEN_SCALES = [1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 3, 3.5, 4, 5];
const TOLERANCE = 0.03;

const initialRatio = window.devicePixelRatio || 1;

/** The entry of `list` nearest to `value`, or null when none is within the tolerance. */
function nearest(value: number, list: number[]): number | null {
  const off = (x: number) => Math.abs(value / x - 1);
  const best = list.reduce((a, b) => (off(b) < off(a) ? b : a));

  return off(best) <= TOLERANCE ? best : null;
}

export function zoomFactor(): number {
  const query = /[?&]menuzoom=([\d.]+)/.exec(location.search);
  if (query && +query[1] > 0) {
    return +query[1];
  }

  const ratio = window.devicePixelRatio || 1;
  if (window.outerWidth && window.innerWidth) {
    const zoom = nearest(window.outerWidth / window.innerWidth, ZOOM_STEPS);
    if (zoom && zoom !== 1 && nearest(ratio / zoom, SCREEN_SCALES)) {
      return zoom;
    }
  }

  const zoom = ratio / initialRatio;
  return Math.abs(zoom - 1) < TOLERANCE ? 1 : zoom;
}
