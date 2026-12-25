// Aero's glass, computed as Windows 7 composites it, where backdrop-filter takes an SVG filter (Chromium). Elsewhere
// windows.css comes near it with CSS's own filters.
//
// Over the picture behind, blurred (B, a Gaussian of deviation 3), in sRGB bytes, with the window colour C:
//   B x blur balance + C x (brightness of B) x afterglow balance + C x colour balance

const SVG = 'http://www.w3.org/2000/svg';

/** The balances Windows 7 writes at its default intensity; an inactive window has other ones. */
const AFTERGLOW = 0.43;
const BALANCES = {
  active: { color: 0.08, blur: 0.49 },
  inactive: { color: 0.4 * 0.08, blur: 0.6 + 0.4 * 0.49 },
};

/** The formula as feColorMatrix's 4 rows of 5. */
export function glassMatrix(color: number[], state: keyof typeof BALANCES): string {
  const balance = BALANCES[state];
  const luma = [0.2126, 0.7152, 0.0722];
  const rows = color.map((byte, channel) => {
    const c = byte / 255;
    const mix = luma.map((l, at) => l * c * AFTERGLOW + (at === channel ? balance.blur : 0));
    return [...mix, 0, c * balance.color];
  });

  return [...rows, [0, 0, 0, 1, 0]].flat().join(' ');
}

/** Gives the frame the glass of this colour; its filters go in `host`, beside it in the same tree. */
export function aeroGlass(frame: HTMLElement, host: Element, color: number[]): void {
  // Safari and Firefox accept url() here and then draw no filter at all
  if (!/Chrome\/\d/.test(navigator.userAgent)) {
    return;
  }

  const svg = document.createElementNS(SVG, 'svg');
  svg.setAttribute('width', '0');
  svg.setAttribute('height', '0');
  svg.setAttribute('aria-hidden', 'true');
  svg.style.position = 'absolute';
  for (const state of ['active', 'inactive'] as const) {
    const filter = svg.appendChild(document.createElementNS(SVG, 'filter'));
    filter.id = `aero-glass-${state}`;
    filter.setAttribute('color-interpolation-filters', 'sRGB');
    const matrix = filter.appendChild(document.createElementNS(SVG, 'feColorMatrix'));
    matrix.setAttribute('values', glassMatrix(color, state));
    frame.style.setProperty(`--glass-${state}`, `blur(3px) url(#${filter.id})`);
  }

  host.append(svg);
  frame.classList.add('aero');
}
