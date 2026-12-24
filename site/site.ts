// What every page of the site does: the header's light and dark switch (the extension's), and the current page's name
// lit in the bar.

import { byId } from '../extension/src/dom';
import { themeSwitch } from '../extension/src/theme';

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
demo?.addEventListener(
  'loadedmetadata',
  (event) => {
    const { w, h } = (event as CustomEvent<{ w: number; h: number }>).detail;
    demo.style.setProperty('--ratio', String(w / h));
  },
  true, // the player's events do not bubble
);
// switches move from here on, not while the page takes its colours
requestAnimationFrame(() => document.body.classList.add('live'));
