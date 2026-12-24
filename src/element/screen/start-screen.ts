// The screen over a movie that does not run yet: the play button, the loading orb or an error. The artwork is Lily
// (ZesCrew2)'s. From the back: black, the pulses of light (while loading), a tint, and the orb in its ring. The orb is
// glass: while loading, what has come in shows through it as water. A click on the play button turns the one into the
// other: the triangle goes, the water and the ring's light come.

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

export type ScreenMode = 'play' | 'load' | 'err';

const MARKUP = `
<i class="tint"></i>
<div class="scr">
  <div class="spot">
    <div class="pulses" aria-hidden="true">${`<i>${pulse}</i>`.repeat(3)}</div>
    <button class="btn" type="button">
      <i class="hole"></i>
      <i class="water"><i class="level">${water}<i class="wave">${wave}</i><i class="wave">${wave}</i><i class="fizz"><i class="deep">${'<i class="bubble"></i>'.repeat(4)}</i></i></i></i>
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

/** Fills `screen` in; `fraction` (0 to 1) is how high the water stands while loading. */
export function drawScreen(
  screen: HTMLElement,
  mode: ScreenMode,
  title: string,
  detail: string,
  fraction: number,
): void {
  const find = <T extends Element = HTMLElement>(selector: string) => screen.querySelector<T>(selector)!;

  if (!screen.firstChild) {
    screen.innerHTML = MARKUP;
    // set from here: a page's Content-Security-Policy can refuse style attributes
    find('.tint').style.backgroundImage = `url(${tint})`;
  }

  if (!screen.classList.contains(mode) || screen.classList.contains('out')) {
    screen.className = 'ov ' + mode + (mode === 'load' && screen.hidden ? ' first' : '');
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
    find('.level').style.transform = `translateY(${down}%)`;
    find('.deep').style.transform = `translateY(${-down}%)`; // the bubbles' way stays where the glass is
    spot.setAttribute('role', 'progressbar');
    spot.setAttribute('aria-label', title);
    spot.setAttribute('aria-valuenow', String(Math.round(fraction * 100)));
  } else {
    for (const name of ['role', 'aria-label', 'aria-valuenow']) {
      spot.removeAttribute(name);
    }
  }
}
