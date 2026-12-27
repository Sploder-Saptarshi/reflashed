// Flash in the page's own frames. A site puts the script into one page; the frames of that page that are the site's too
// get it as well, with the page's options. (The extension runs in every frame by itself.)

import { Reflashed, type ReflashedGlobal } from '../options/config';
import { scriptUrl } from '../runtime';

const FRAMES = 'iframe,frame';
const CHECK_MS = 100;

/** A page that wants to be left alone says so on its <html>; Ruffle's name for it counts too. */
const OPT_OUT = 'html[data-reflashed-optout],html[data-ruffle-optout]';

function addPlayer(frame: Window): void {
  let page: Document;
  try {
    page = frame.document;
    // taken out of the page meanwhile
    if (!page?.documentElement) {
      return;
    }
  } catch {
    // of another site
    return;
  }

  if (frame.Reflashed || page.querySelector(OPT_OUT)) {
    return;
  }

  // the frame's own object: the script fills it in
  frame.Reflashed = { config: { ...Reflashed.config } } as ReflashedGlobal;
  const script = page.createElement('script');
  script.src = scriptUrl;
  (page.head ?? page.documentElement).append(script);

  // The script is lost, without a word, when the frame gets another document before it has run: from a document.write(),
  // or from the browser, which replaces a new frame's empty one.
  const check = setInterval(() => {
    let isThere = true;
    try {
      isThere = frame.document.contains(script);
    } catch {
      clearInterval(check); // the frame has gone to another site
    }

    if (!isThere) {
      clearInterval(check);
      if (!frame.Reflashed?.__loaded) {
        delete frame.Reflashed;
        addPlayer(frame);
      }
    }
  }, CHECK_MS);
  script.onload = script.onerror = () => clearInterval(check);
}

const seen = new WeakSet<Element>();

function watchFrame(frame: HTMLIFrameElement | HTMLFrameElement): void {
  if (seen.has(frame)) {
    return;
  }

  seen.add(frame);
  // kept from now: the page's own listener may take the frame out before ours runs
  const inside = frame.contentWindow;
  if (!inside) {
    return;
  }

  // once it has loaded: a script that comes earlier is gone when the frame's page takes the place of the empty one
  frame.addEventListener('load', () => addPlayer(inside));
  try {
    // not yet in the empty page that a frame has before its own: they share the window, and the script would be lost
    const { readyState, URL: address } = inside.document;
    const isComing =
      address === 'about:blank' &&
      ((frame.hasAttribute('src') && frame.src !== address) || frame.hasAttribute('srcdoc'));
    if (readyState === 'complete' && !isComing) {
      addPlayer(inside);
    }
  } catch {
    // of another site
  }
}

export function watchFrames(): void {
  const watchAll = () => document.querySelectorAll<HTMLIFrameElement>(FRAMES).forEach(watchFrame);

  watchAll();
  new MutationObserver((changes) => {
    const isFrame = (node: Node) =>
      node.nodeType === 1 && ((node as Element).matches(FRAMES) || !!(node as Element).querySelector(FRAMES));
    if (changes.some(({ addedNodes }) => [...addedNodes].some(isFrame))) {
      watchAll();
    }
  }).observe(document, { childList: true, subtree: true });
}
