// Finding the page's Flash content and putting players in its place.

import { FLASH_TYPES } from '../../common/flash-types';
import { isTransparent } from '../../common/wmode';
import { config, extension, logError, Reflashed, TAG } from '../options/config';
import { cssSize, HTML_PARAMS, type HtmlParams } from '../options/html-params';
import { definePlayer, type ReflashedPlayer } from '../player-element';
import { NEWGROUNDS_NOTICE, onNewgrounds, takeNewgrounds } from './newgrounds';

const FLASH_CLASS_ID = 'clsid:d27cdb6e-ae6d-11cf-96b8-444553540000';

/** The page's additions are looked at this long after the last one: those that follow closely, in one go. */
const SCAN_DELAY_MS = 10;

/** Attributes the replacement keeps: scripts and style sheets find the element by them. */
const KEPT_ATTRIBUTES = ['id', 'name', 'class', 'title', 'style', 'align', 'hspace', 'vspace'];

/** A browser's own size for an <object> or <embed> that has none: not one the page asked for. */
const DEFAULT_WIDTH = 300;
const DEFAULT_HEIGHT = 150;

const lower = (text: string | null | undefined) => (text ?? '').trim().toLowerCase();
const isSwfAddress = (url: string | null) => !!url && /\.(?:swf|spl)(?:$|[?#])/i.test(url.trim());

/** The parameters of one element: attributes of an <embed>, <param> children of an <object>. */
function paramsOf(el: Element): Record<string, string> {
  const params: Record<string, string> = {};
  if (el.localName === 'embed') {
    for (const name of [...HTML_PARAMS, 'movie', 'src']) {
      const value = el.getAttribute(name);
      if (value !== null) {
        params[name] = value;
      }
    }

    return params;
  }

  for (const child of el.children) {
    const name = child.matches('param') ? lower(child.getAttribute('name')) : '';
    if (name && !(name in params)) {
      params[name] = child.getAttribute('value') || '';
    }
  }

  return params;
}

function movieAddress(el: Element): string | null {
  if (el.localName === 'embed') {
    return el.getAttribute('src');
  }

  const params = paramsOf(el);
  return params.movie || params.src || el.getAttribute('data') || null;
}

/**
 * YouTube's old Flash embeds: browsers turn those into YouTube's own player themselves, over https: only. True: this is
 * one (and its address is now such that they do).
 */
function isYouTube(el: Element): boolean {
  const address = movieAddress(el);
  let url: URL;
  try {
    url = new URL(address!, document.baseURI);
  } catch {
    return false;
  }

  if (
    !url.pathname.startsWith('/v/') ||
    !/^(?:(?:www\.|m\.)?youtube(?:-nocookie)?\.com|youtu\.be)$/i.test(url.hostname)
  ) {
    return false;
  }

  if (url.protocol === 'http:' && location.protocol === 'https:') {
    url.protocol = 'https:';
  }

  const attribute = el.localName === 'embed' ? 'src' : 'data';
  if (el.getAttribute(attribute) !== url.href && (url.href !== address || attribute === 'data')) {
    el.setAttribute(attribute, url.href);
  }

  return true;
}

function isFlash(el: Element): boolean {
  if (isYouTube(el) || el.closest('video,audio')) {
    return false;
  }

  if (FLASH_TYPES.includes(lower(el.getAttribute('type')))) {
    return true;
  }

  return (
    (el.localName !== 'embed' && lower(el.getAttribute('classid')) === FLASH_CLASS_ID) ||
    isSwfAddress(movieAddress(el))
  );
}

/** What the markup says, together with that of the Flash elements inside (<object><object>, <object><embed>). */
function describe(el: Element) {
  const elements = [el, ...[...el.querySelectorAll('object,embed')].filter(isFlash)];
  const first = (read: (e: Element) => string | null) => elements.map(read).find(Boolean) ?? null;

  return {
    url: first(movieAddress),
    params: elements.map(paramsOf).reduceRight((all, params) => ({ ...all, ...params }), {}),
    width: first((e) => e.getAttribute('width')),
    height: first((e) => e.getAttribute('height')),
  };
}

/** Its size as the page gives it, or null: then the player takes the SWF's. */
function pageSize(attribute: string | null, style: string, laidOut: number, byDefault: number) {
  return (
    cssSize(attribute) ||
    cssSize(style) ||
    (laidOut && Math.round(laidOut) !== byDefault ? laidOut + 'px' : null)
  );
}

function replace(el: HTMLElement): void {
  const { url, params: given, width, height } = describe(el);
  if (!url) {
    return;
  }

  definePlayer();

  const tag = extension ? extension.tag(el.localName) : TAG;
  const player = document.createElement(tag) as ReflashedPlayer;
  const kept = tag === TAG ? KEPT_ATTRIBUTES : el.getAttributeNames().filter((name) => !/^on/i.test(name));
  for (const name of kept) {
    const value = el.getAttribute(name);
    if (value !== null) {
      player.setAttribute(name, value);
    }
  }

  const box = el.getBoundingClientRect();
  const playerWidth = pageSize(width, el.style.width, box.width, DEFAULT_WIDTH);
  const playerHeight = pageSize(height, el.style.height, box.height, DEFAULT_HEIGHT);
  // as attributes, which the page's style sheets beat as they do an <embed>'s
  if (playerWidth && !player.hasAttribute('width')) {
    player.setAttribute('width', playerWidth);
  }

  if (playerHeight && !player.hasAttribute('height')) {
    player.setAttribute('height', playerHeight);
  }

  const color = given.bgcolor?.trim() ?? '';
  if (isTransparent(given.wmode?.trim())) {
    player.style.background = 'transparent';
  } else if (/^#?[0-9a-f]{3,8}$/i.test(color)) {
    player.style.background = color.startsWith('#') ? color : '#' + color;
  }

  const params: HtmlParams = {};
  for (const name of HTML_PARAMS) {
    if (name in given) {
      params[name] = given[name];
    }
  }

  params.scale = lower(given.scale);
  if (!params.scale) {
    delete params.scale;
  }

  player.original = el;
  player.params = params;
  el.replaceWith(player);
  player
    .load(new URL(url, document.baseURI).href, {
      swfBase: params.base ? new URL(params.base, document.baseURI).href : undefined,
    })
    .catch(logError);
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
  }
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

  for (const el of root.querySelectorAll<HTMLElement>('object,embed')) {
    if (!el.isConnected || !isFlash(el)) {
      continue;
    }

    // one inside another: the outer one stands for both
    const outer = el.parentElement?.closest('object');
    if (!outer || !outer.isConnected || !isFlash(outer)) {
      replace(el);
    }
  }
}

/** Replaces what is there, and what scripts add later. */
export function watchPage(): void {
  const content = 'object,embed,' + RUFFLES + (extension && onNewgrounds ? ',' + NEWGROUNDS_NOTICE : '');
  const holdsFlash = (node: Node) =>
    node instanceof Element && (node.matches(content) || !!node.querySelector(content));

  let timer = 0;
  const observer = new MutationObserver((changes) => {
    if (changes.some((change) => [...change.addedNodes].some(holdsFlash))) {
      clearTimeout(timer);
      timer = window.setTimeout(scan, SCAN_DELAY_MS);
    }
  });

  const start = () => {
    scan();
    observer.observe(document.documentElement, { childList: true, subtree: true });
  };

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', start, { once: true });
  } else {
    start();
  }
}
