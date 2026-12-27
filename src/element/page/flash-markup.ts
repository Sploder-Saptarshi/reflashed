// What the markup of an <object> or <embed> says, and whether a player takes its place: as Ruffle decides it, so that
// pages made for Ruffle work.

import { FLASH_TYPES } from '../../common/flash-types';
import { HTML_PARAMS, type HtmlParams } from '../options/html-params';

const FLASH_CLASS_ID = 'clsid:d27cdb6e-ae6d-11cf-96b8-444553540000';

/** Types that servers give anything: Flash if the file is called so. */
const ANY_TYPES = ['application/octet-stream', 'binary/octet-stream'];

export const lower = (text: string | null | undefined) => (text ?? '').trim().toLowerCase();

/** By nodeName, which our own elements have from the one they stand for. */
const isEmbed = (el: Element) => el.nodeName.toUpperCase() === 'EMBED';

/** The <param> children of an <object>, by their names in lower case. */
function paramsOf(el: Element): Map<string, string> {
  const params = new Map<string, string>();
  for (const child of el.children) {
    const name = child.localName === 'param' ? lower(child.getAttribute('name')) : '';
    if (name && !params.has(name)) {
      params.set(name, child.getAttribute('value') || '');
    }
  }

  return params;
}

function movieAddress(el: Element): string | null {
  if (isEmbed(el)) {
    return el.getAttribute('src');
  }

  const params = paramsOf(el);
  return el.getAttribute('data') || params.get('movie') || params.get('src') || null;
}

/** The movie of an element, and its parameters: those of an <object> are its <param>s or else its attributes. */
export function describe(el: Element): { url: string | null; params: HtmlParams } {
  const given = isEmbed(el) ? null : paramsOf(el);
  const params: HtmlParams = {};
  for (const name of HTML_PARAMS) {
    const value = given?.get(name) ?? el.getAttribute(name);
    if (value !== null) {
      params[name] = value;
    }
  }

  return { url: movieAddress(el), params };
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

  const attribute = isEmbed(el) ? 'src' : 'data';
  if (el.getAttribute(attribute) !== url.href && (url.href !== address || attribute === 'data')) {
    el.setAttribute(attribute, url.href);
  }

  return true;
}

function isSwf(address: string, type: string): boolean {
  if (FLASH_TYPES.includes(type)) {
    return true;
  }

  if (type && !ANY_TYPES.includes(type)) {
    return false;
  }

  try {
    return /\.(?:swf|spl)$/i.test(new URL(address, document.baseURI).pathname);
  } catch {
    return false;
  }
}

/** Whether a player takes the element's place. */
export function isReplaceable(el: Element): boolean {
  const address = movieAddress(el);
  if (!address || el.closest('video,audio') || isYouTube(el)) {
    return false;
  }

  if (!isEmbed(el)) {
    if (el.querySelector('ruffle-object,ruffle-embed,reflashed-player')) {
      return false;
    }

    const classId = lower(el.getAttribute('classid'));
    if (classId) {
      // For Internet Explorer: other browsers take the <embed> or <object> that is in it for them.
      return classId === FLASH_CLASS_ID && !innerFlash(el).length;
    }
  }

  return isSwf(address, lower(el.getAttribute('type')));
}

/** The elements in it that a player could take the place of. */
export const innerFlash = (el: Element) => [...el.querySelectorAll('object,embed')].filter(isReplaceable);
