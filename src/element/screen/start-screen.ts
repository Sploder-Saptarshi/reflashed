// The screen over a movie that does not run yet: the play button, the loading ring or an error.

import type { Download } from '../runtime';

export type ScreenMode = 'play' | 'load' | 'err';

const MARKUP = `
<div class="scr">
  <button class="btn" type="button">
    <svg viewBox="0 0 100 100" aria-hidden="true">
      <circle class="ring" cx="50" cy="50" r="47"/>
      <circle class="val" cx="50" cy="50" r="47" pathLength="100" stroke-dasharray="100" stroke-dashoffset="100"/>
      <path class="tri" d="M38 33.5v33a2.5 2.5 0 0 0 3.8 2.1l26-16.5a2.5 2.5 0 0 0 0-4.2l-26-16.5a2.5 2.5 0 0 0-3.8 2.1z"/>
      <path class="bang" d="M45.5 28h9l-1.5 29h-6zM50 63a5 5 0 1 1 0 10a5 5 0 1 1 0-10z"/>
      <text class="pc" x="50" y="59"></text>
    </svg>
    <i class="spin"></i>
  </button>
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

/** Fills `screen` in; `fraction` (0 to 1) is the loading ring's. */
export function drawScreen(
  screen: HTMLElement,
  mode: ScreenMode,
  title: string,
  detail: string,
  fraction: number,
): void {
  if (!screen.firstChild) {
    screen.innerHTML = MARKUP;
  }

  const find = <T extends Element = HTMLElement>(selector: string) => screen.querySelector<T>(selector)!;

  if (!screen.classList.contains(mode) || screen.classList.contains('out')) {
    screen.className = 'ov ' + mode + (mode === 'load' && screen.hidden ? ' first' : '');
  }

  screen.hidden = false;
  find('.t').textContent = title;
  find('.d').textContent = detail;

  const button = find<HTMLButtonElement>('.btn');
  const label = mode === 'play' ? 'Click to play' : title + (detail ? ` (${detail})` : '');

  button.disabled = mode !== 'play';
  if (button.title !== label) {
    button.title = label;
    button.setAttribute('aria-label', label);
  }

  if (mode === 'load') {
    const percent = Math.round(fraction * 100);
    find('.pc').textContent = percent + '%';
    find<SVGCircleElement>('.val').style.strokeDashoffset = String(100 - percent);
  }
}
