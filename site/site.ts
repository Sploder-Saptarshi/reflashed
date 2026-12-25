// What every page of the site does: the header's light and dark switch (the extension's), and the current page's name
// lit in the bar.

import type { ReflashedPlayer } from '../src/element/player-element';
import { byId } from '../extension/src/dom';
import { themeSwitch } from '../extension/src/theme';
import { aeroGlass } from '../src/windows/glass';

/** A host may drop the .html of an address, and the front page's name is not in it. */
const pageName = (address: string) =>
  new URL(address).pathname.replace(/\.html$/, '').replace(/\/index$/, '/');

themeSwitch(byId('dark'));
for (const link of document.querySelectorAll<HTMLAnchorElement>('nav a')) {
  if (pageName(link.href) === pageName(location.href)) {
    link.setAttribute('aria-current', 'page');
  }
}
// the demo's window takes the shape of whatever movie it holds, once the player has read its size
const demo = document.querySelector<HTMLElement>('.demo');
// its glass as Windows 7 computes it, in the green of site.css
const frame = demo?.querySelector<HTMLElement>('.window');
if (demo && frame) {
  aeroGlass(frame, demo, [0x2f, 0xb4, 0x5c]);
}
demo?.addEventListener(
  'loadedmetadata',
  (event) => {
    const { w, h } = (event as CustomEvent<{ w: number; h: number }>).detail;
    demo.style.setProperty('--ratio', String(w / h));
  },
  true, // the player's events do not bubble
);
// the visitor's own movie plays in the same window
// (by its place, not its tag: see site.css)
const player = () => demo?.querySelector('.screen')?.firstElementChild as ReflashedPlayer | null;
const pick = document.querySelector<HTMLInputElement>('input[type=file]');
document.querySelector('.open')?.addEventListener('click', () => pick?.click());
const open = (file: File | undefined) =>
  file?.arrayBuffer().then((buffer) => {
    const movie = {
      bytes: new Uint8Array(buffer),
      name: file.name,
      url: `file:///${encodeURIComponent(file.name)}`,
    };
    // In place of the one that is there. Just chosen: no play button.
    return player()?._reload(movie, { config: { autoplay: 'on' } });
  });
pick?.addEventListener('change', () => {
  void open(pick.files?.[0]);
  pick.value = ''; // so that the same file counts as a new choice
});
if (demo) {
  // a file dropped anywhere on the page: without preventDefault the browser would open or save it itself
  const carriesFile = (event: DragEvent) => !!event.dataTransfer?.types.includes('Files');
  addEventListener('dragover', (event) => {
    if (carriesFile(event)) {
      event.preventDefault();
    }
  });
  addEventListener('drop', (event) => {
    if (carriesFile(event)) {
      event.preventDefault();
      void open(event.dataTransfer!.files[0]);
    }
  });
}
// what the movie trace()s, in the browser's console (demo.html turns the events on)
demo?.addEventListener(
  'reflashed-trace',
  (event) => console.log((event as CustomEvent<string>).detail),
  true,
);
// switches move from here on, not while the page takes its colours
requestAnimationFrame(() => document.body.classList.add('live'));
