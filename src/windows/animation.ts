// How Windows 7's windows open and close, measured frame by frame from a recording: a window comes up tilted and a
// little small, and tilts the other way as it goes.

interface Step {
  /** Milliseconds from the start. */
  at: number;
  opacity: number;
  scale: number;
  /** In 1/100,000 of a pixel. */
  perspective: number;
  y: number;
}

const step = (at: number, opacity: number, scale: number, perspective: number, y: number): Step => ({
  at,
  opacity,
  scale,
  perspective,
  y,
});

const OPENING = [
  step(0, 0, 0.925, 30, -1.6),
  step(10, 0.12, 0.928, 29, -1.6),
  step(43, 0.42, 0.9395, 25, -1.6),
  step(77, 0.54, 0.95, 19, -1.4),
  step(110, 0.64, 0.9595, 16, -1.1),
  step(143, 0.76, 0.969, 11, -0.8),
  step(177, 0.845, 0.977, 7, -0.5),
  step(210, 0.91, 0.984, 4, -0.3),
  step(243, 0.97, 0.992, 1.5, -0.1),
  step(265, 1, 1, 0, 0),
];

const CLOSING = [
  step(0, 1, 1, 0, 0),
  step(50, 0.99, 0.998, 0, 0),
  step(83, 0.965, 0.994, -1, 0),
  step(117, 0.91, 0.9883, -2.5, 0),
  step(150, 0.8, 0.9813, -7.5, 0),
  step(183, 0.58, 0.971, -16, 0),
  step(217, 0.24, 0.9606, -30, 0),
  step(250, 0, 0.948, -45, 0),
];

/** null for visitors who want no motion. */
function animate(element: HTMLElement, steps: Step[]): Animation | null {
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) {
    return null;
  }

  const duration = steps[steps.length - 1].at;
  const frames = steps.map(({ at, opacity, scale, perspective, y }) => ({
    offset: at / duration,
    opacity,
    transform: `translateY(${y}px) matrix3d(${scale},0,0,0,0,${scale},0,${perspective * 1e-5},0,0,1,0,0,0,0,1)`,
  }));

  return element.animate(frames, { duration });
}

export const animateOpening = (element: HTMLElement) => animate(element, OPENING);
export const animateClosing = (element: HTMLElement) => animate(element, CLOSING);
