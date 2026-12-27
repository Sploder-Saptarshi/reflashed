// The screen over a movie that does not run yet: the play button, the loading orb or an error. The artwork is Lily
// (ZesCrew2)'s. From the back: black, the pulses of light (while loading), a tint, and the orb in its ring. The orb is
// glass: while loading, what has come in shows through it as water. A click on the play button turns the one into the
// other: the triangle goes, the water and the ring's light come.

import { listOf } from '../../common/list-of';
import type { Download } from '../runtime';
import errorOrb from './art/orb-error.svg';
import orbGlass from './art/orb-glass.svg';
import orbMark from './art/orb-mark.svg';
import orbShine from './art/orb-shine.svg';
import pulse from './art/pulse.svg';
import ring from './art/ring.svg';
import spinner from './art/spinner.svg';
import tint from './art/tint.webp';
import water from './art/water.svg';
import wave from './art/wave.svg';
import { sum } from '../../common/sum';

export type ScreenMode = 'play' | 'load' | 'err';

const MARKUP = `
<i class="tint"></i>
<div class="scr">
  <div class="spot">
    <div class="pulses" aria-hidden="true">${`<i>${pulse}</i>`.repeat(3)}</div>
    <button class="btn" type="button">
      <i class="hole"></i>
      <i class="water"><i class="level">${water}${`<i class="wave"><i class="swell">${wave}</i></i>`.repeat(3)}<i class="fizz"><i class="deep">${'<i class="bubble"></i>'.repeat(4)}</i></i></i></i>
      <i class="orb glass">${orbGlass}</i>
      <i class="orb mark">${orbMark}</i>
      <i class="orb shine">${orbShine}</i>
      <i class="orb err">${errorOrb}</i>
      <i class="ring">${ring}</i>
      <i class="spin">${spinner}</i>
    </button>
  </div>
  <div class="txt"><div class="t"></div><div class="d"></div></div>
</div>`.replace(/>\s+</g, '><');

/** Bytes as text: 340 KB, 2.1 MB. */
export const formatSize = (bytes: number) =>
  bytes < 1e6
    ? Math.max(1, Math.round(bytes / 1000)) + ' KB'
    : (bytes / 1e6).toFixed(bytes < 1e7 ? 1 : 0) + ' MB';

/** How far a download is: from 0 to 1 when its size is known, else a guess that slows down. */
export function downloadedPart({ done, loaded, total }: Download): number {
  if (done) {
    return 1;
  }

  return total ? Math.min(1, loaded / total) : loaded / (loaded + 4e6);
}

/** "2.1 MB of 8.4 MB · 1.2 MB/s" */
export function describeDownload({ loaded, total, startedAt }: Download): string {
  if (!loaded) {
    return '';
  }

  const seconds = (performance.now() - startedAt) / 1000;
  const size = total ? `${formatSize(loaded)} of ${formatSize(total)}` : formatSize(loaded);
  return size + (seconds > 0.7 ? ` · ${formatSize(loaded / seconds)}/s` : '');
}

const between = (low: number, high: number) => low + Math.random() * (high - low);

/**
 * A surface of sharp, uneven crests for art/wave.svg: a hundred units drawn by lot, then the same again, so that
 * sliding by half shows no seam.
 */
function crests(): string {
  const count = Math.round(between(3, 5));
  const widths = listOf(count, () => between(0.6, 1.4));
  const unit = 100 / sum(widths);
  const waves = widths.map((width, i) => ({
    width: width * unit,
    peak: between(0.45, 0.75), // where along it the tip is
    height: between(0.5, 3.5), // y of the tip, from the top
    trough: i === count - 1 ? 8 : between(8, 10),
  }));
  let x = 0;
  let y = 8;
  let path = 'M0 8';
  for (const { width, peak, height, trough } of [...waves, ...waves]) {
    const tip = x + width * peak;
    // both sides hollow, which makes the tip sharp
    path += `Q${tip - width * peak * 0.2} ${y} ${tip} ${height}`;
    path += `Q${tip + width * (1 - peak) * 0.2} ${trough} ${x + width} ${trough}`;
    x += width;
    y = trough;
  }
  return path;
}

/** Gives an element's animation its own pace, and starts it somewhere on its way. */
function pace(element: HTMLElement, low: number, high: number): void {
  const seconds = between(low, high);
  element.style.animationDuration = `${seconds}s`;
  element.style.animationDelay = `${-between(0, seconds)}s`;
}

function place(bubble: HTMLElement): void {
  bubble.style.setProperty('--x', `${between(24, 68)}%`);
  bubble.style.setProperty('--size', `${between(4, 9)}%`);
}

/**
 * Draws the water by lot, so that it does not go round in a loop one can see: each wave has its own crests, length,
 * pace and swell, none in step with another, and a bubble comes up somewhere else each time.
 */
function scatter(screen: HTMLElement): void {
  screen.querySelectorAll<HTMLElement>('.wave').forEach((wave, i) => {
    const top = crests();
    const [fill, edge] = wave.querySelectorAll('path');
    fill.setAttribute('d', `${top}V16H0z`);
    edge.setAttribute('d', top);
    wave.style.width = `${between(200, 260) + (2 - i) * 60}%`; // the ones behind are longer
    pace(wave, 1.3 + (2 - i) * 0.6, 1.9 + (2 - i) * 0.9);
    pace(wave.querySelector<HTMLElement>('.swell')!, 0.9, 2.3);
  });
  for (const bubble of screen.querySelectorAll<HTMLElement>('.bubble')) {
    place(bubble);
    pace(bubble, 1.4, 2.8);
    bubble.addEventListener('animationiteration', () => {
      // only as it sets out, unseen: an event held up by a busy page would move it in the middle of its way
      if ((bubble.getAnimations()[0]?.effect?.getComputedTiming().progress ?? 1) < 0.1) {
        place(bubble);
      }
    });
  }
}

/** Fills `screen` in; `fraction` (0 to 1) is how high the water stands while loading. */
export function drawScreen(
  screen: HTMLElement,
  mode: ScreenMode,
  title: string,
  detail: string,
  fraction: number,
): void {
  const fresh = screen.hidden; // nothing of it has been seen

  const find = <T extends Element = HTMLElement>(selector: string) => screen.querySelector<T>(selector)!;

  if (!screen.firstChild) {
    screen.innerHTML = MARKUP;
    // set from here: a page's Content-Security-Policy can refuse style attributes
    find('.tint').style.backgroundImage = `url(${tint})`;
    scatter(screen);
  }

  if (!screen.classList.contains(mode) || screen.classList.contains('out')) {
    // the play button that the loading ends in arrives with a bounce (player-element.css)
    const landing = mode === 'play' && !screen.hidden && screen.classList.contains('load');
    screen.className =
      'ov ' +
      mode +
      (mode === 'load' && (fresh || screen.classList.contains('first')) ? ' first' : '') +
      (landing ? ' landed' : '');
  }

  // while loading the second line always says something, so that nothing moves when it does
  const line = detail || (mode === 'load' ? Math.round(fraction * 100) + '%' : '');

  screen.hidden = false;
  find('.t').textContent = title;
  find('.d').textContent = line;

  const button = find<HTMLButtonElement>('.btn');
  const label = mode === 'play' ? 'Click to play' : title + (line ? ` (${line})` : '');

  button.disabled = mode !== 'play';
  if (button.title !== label) {
    button.title = label;
    button.setAttribute('aria-label', label);
  }

  // the water is the progress bar: say so to those who do not see it
  const spot = find('.spot');
  if (mode === 'load') {
    // the surface stands as high in the glass as the start has come
    const down = (1 - fraction) * 100;
    if (fresh) {
      // from an empty glass, also where the movie was at hand: a transition needs a state to start from
      find('.level').style.transform = 'translateY(100%)';
      find('.deep').style.transform = 'translateY(-100%)';
      void find('.level').offsetWidth;
    }

    find('.level').style.transform = `translateY(${down}%)`;
    find('.deep').style.transform = `translateY(${-down}%)`; // the bubbles' way stays where the glass is
    spot.setAttribute('role', 'progressbar');
    spot.setAttribute('aria-label', title);
    spot.setAttribute('aria-valuenow', String(Math.round(fraction * 100)));
  } else {
    find('.level').style.transform = 'translateY(100%)'; // it runs out
    find('.deep').style.transform = 'translateY(-100%)';
    for (const name of ['role', 'aria-label', 'aria-valuenow']) {
      spot.removeAttribute(name);
    }
  }
}
