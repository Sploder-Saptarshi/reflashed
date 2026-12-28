// Finding the page's Flash content and putting players in its place.

import { isTiny } from '../autoplay';
import { config, extension, Reflashed, TAG } from '../options/config';
import { cssSize } from '../options/html-params';
import { definePlayer, type ReflashedPlayer } from '../player-element';
import { isPlayerLocal, loadWasm } from '../runtime';
import { innerFlash, isReplaceable } from './flash-markup';
import { answerFor, answerToName } from './lookups';
import { NEWGROUNDS_NOTICE, onNewgrounds, takeNewgrounds } from './newgrounds';

/** A browser's own size for an <object> or <embed> that has none: not one the page asked for. */
const DEFAULT_SIZE = { width: 300, height: 150 };
const AXES = ['width', 'height'] as const;

/** A movie waits for the rest of the page, which may still configure us, but not longer than this. */
const MAX_WAIT_MS = 1000;

const isPageLoading = () => document.readyState === 'loading';

const pageParsed = new Promise<void>((resolve) => {
  if (isPageLoading()) {
    document.addEventListener('DOMContentLoaded', () => resolve(), { once: true });
  } else {
    resolve();
  }
});

/** Its size on this axis as the element itself gives it. */
const givenSize = (el: HTMLElement, axis: 'width' | 'height') =>
  cssSize(el.getAttribute(axis)) || cssSize(el.style[axis]);

/** The browser has not read all of it: more may follow, and its style sheets. */
function isIncomplete(el: HTMLElement): boolean {
  if (!isPageLoading()) {
    return false;
  }

  if (!AXES.every((axis) => givenSize(el, axis))) {
    return true;
  }

  // something after the outermost <object>, or after what that is in
  let node: Node | null = el;
  for (let outer: Element | null = el; outer; outer = outer.parentElement?.closest('object') ?? null) {
    node = outer;
  }

  if (node === el && el.localName === 'embed') {
    return false;
  }

  while (node && !node.nextSibling) {
    node = node.parentNode;
  }

  return !node;
}

/** A script that looked the element up before we came goes on styling that one: scales it to the screen, or hides it. */
function followStyle(from: Element, to: Element): void {
  new MutationObserver(() => to.setAttribute('style', from.getAttribute('style') ?? '')).observe(from, {
    attributeFilter: ['style'],
  });
}

/** What undoes each replacement. */
const undo = new Map<ReflashedPlayer, () => void>();

function replace(el: HTMLElement): void {
  definePlayer();

  // one inside another: the outer one stands for both
  const inners = el.localName === 'object' ? [...innerFlash(el)] : [];
  const removed = inners.map((inner) => ({ inner, parent: inner.parentNode! }));
  inners.forEach((inner) => inner.remove());

  const player = document.createElement(extension ? extension.tag(el.localName) : TAG) as ReflashedPlayer;
  for (const { name, value } of el.attributes) {
    try {
      player.setAttribute(name, value);
    } catch {
      // the parser takes names that setAttribute() does not
    }
  }

  // where neither its attributes nor its style have one: what the page's style sheets made of it
  const unsized = AXES.filter((axis) => !givenSize(el, axis));
  if (unsized.length) {
    const box = el.getBoundingClientRect();
    for (const axis of unsized) {
      if (box[axis] && Math.round(box[axis]) !== DEFAULT_SIZE[axis]) {
        player._setPageSize(axis, box[axis] + 'px');
      }
    }
  }

  const outer = el.parentElement?.closest<HTMLElement>('object');
  player.original = el;
  player.append(...el.children);
  el.replaceWith(player);
  followStyle(el, player);
  answerToName(player);
  const unanswer = outer && answerFor(outer, player);
  undo.set(player, () => {
    unanswer?.();
    el.append(...player.children);
    removed.forEach(({ inner, parent }) => parent.appendChild(inner));
    // as the page's scripts have styled it since
    const style = player.getAttribute('style');
    if (style !== null) {
      el.setAttribute('style', style);
    }

    player.replaceWith(el);
  });

  // compiled while the page loads: a script may soon call its movies, or the visitor click one
  if (isPlayerLocal()) {
    loadWasm().catch(() => {});
  }

  const play = () => {
    // a script may have given it another movie, or taken it out
    if (player.state === 'idle' && !player._given && player.isConnected) {
      player._playMarkup();
    }
  };

  // some pages ask such a movie whether Flash is there, and give up within half a second
  if (isTiny(player)) {
    play();
  } else {
    void Promise.race([pageParsed, new Promise((resolve) => setTimeout(resolve, MAX_WAIT_MS))]).then(play);
  }
}

/**
 * A userscript may start after the site's own Ruffle has put its elements in place of the page's: those become <object>
 * and <embed> again, with the attributes and children that Ruffle moved over. Its movie starts again in our player.
 */
const RUFFLES = 'ruffle-object,ruffle-embed';

function takeBack(root: ParentNode): void {
  const Player = customElements.get(TAG);
  for (const theirs of root.querySelectorAll(RUFFLES)) {
    // ours carry these names too
    if (Player && theirs instanceof Player) {
      continue;
    }

    const original = document.createElement(theirs.localName.slice('ruffle-'.length));
    for (const { name, value } of theirs.attributes) {
      original.setAttribute(name, value);
    }

    original.append(...theirs.childNodes);
    theirs.replaceWith(original);
    followStyle(theirs, original);
  }
}

/** Something of the page's was not complete at the last look. */
let isUnfinished = false;

/** Stops our players, and the page has its own elements again. */
export function giveBack(): void {
  // the outer ones last: what was put into one comes out with it
  [...undo].reverse().forEach(([player, restore]) => player.isConnected && restore());
  undo.clear();
}

/** Replaces the Flash content that is in the page now. */
export function scan(root: ParentNode = document): void {
  if (Reflashed.deactivated || config().polyfills === false) {
    return;
  }

  takeBack(root);
  // the extension and the userscript only: Newgrounds' own site
  if (extension && onNewgrounds) {
    takeNewgrounds();
  }

  isUnfinished = false;
  for (const tag of ['object', 'embed']) {
    for (const el of root.querySelectorAll<HTMLElement>(tag)) {
      if (!el.isConnected || !isReplaceable(el)) {
        continue;
      }

      if (isIncomplete(el)) {
        isUnfinished = true;
      } else {
        replace(el);
      }
    }
  }
}

/** Replaces what is there, what the browser reads or scripts add later, and what scripts make Flash only then. */
export function watchPage(): void {
  const content = 'object,embed,' + RUFFLES + (extension && onNewgrounds ? ',' + NEWGROUNDS_NOTICE : '');
  const holdsFlash = (node: Node) =>
    node.nodeType === 1 && ((node as Element).matches(content) || !!(node as Element).querySelector(content));

  const isNews = ({ type, target, addedNodes }: MutationRecord) =>
    type === 'attributes'
      ? (target as Element).matches('object,embed,object>param')
      : [...addedNodes].some(holdsFlash);

  const observer = new MutationObserver((changes) => {
    if (isUnfinished || changes.some(isNews)) {
      scan();
    }
  });
  const observe = () =>
    observer.observe(document, {
      childList: true,
      subtree: true,
      attributeFilter: ['src', 'data', 'type', 'classid', 'value'],
    });

  scan();
  void pageParsed.then(() => scan());
  observe();

  // a script that writes the whole page anew (often a frame's) ends the watching with the old one
  for (const name of ['open', 'write', 'writeln'] as const) {
    const native = Document.prototype[name] as (...args: unknown[]) => unknown;
    Document.prototype[name] = function (this: Document, ...args: unknown[]) {
      const before = this.documentElement;
      const answer = native.apply(this, args);
      if (this === document && this.documentElement !== before) {
        observe();
        scan();
      }

      return answer;
    } as never;
  }
}
