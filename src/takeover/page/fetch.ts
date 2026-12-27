// A movie's requests from a page.

import { errorText, makeResponse } from '../messages';
import { ask } from './bridge-client';
import { page } from './ruffle/config';

const browserFetch = window.fetch;
const nativeFetch = browserFetch.bind(window);

/** Whether the page has put its own fetch in the browser's place. */
const isHooked = () => window.fetch !== browserFetch;

const isRead = (init: RequestInit) => !init.method || /^(GET|HEAD)$/i.test(init.method);

/**
 * In this order: on a page that uses Ruffle its own fetch, if it has one (archives that keep a movie's files in a zip
 * do), with a Request, as Ruffle calls it; as the page (its cookies, its CORS rights); the same without cookies; the extension, by
 * Flash's own rules (policy.ts).
 */
export async function pageFetch(url: string, init: RequestInit = {}): Promise<Response> {
  const read = isRead(init);
  const withoutCookies =
    read && init.credentials === 'include' ? { ...init, credentials: 'omit' as const } : null;
  let error: unknown;

  if (page.usesRuffle && isHooked()) {
    for (const attempt of withoutCookies ? [init, withoutCookies] : [init]) {
      try {
        return await window.fetch(new Request(new URL(url, document.baseURI), attempt));
      } catch (e) {
        error = e;
      }
    }
  }

  if (!error || read) {
    try {
      return await nativeFetch(url, init);
    } catch (e) {
      error = e;
    }
  }

  const { origin, protocol, href } = location;
  if (new URL(url, href).origin === origin && !/^https?:/.test(protocol)) {
    throw error;
  }

  if (withoutCookies) {
    try {
      return await nativeFetch(url, withoutCookies);
    } catch {
      // the extension, then
    }
  }

  try {
    const { body, ...head } = await ask('fetch', {
      url: new URL(url, href).href,
      method: init.method || 'GET',
      headers: { ...(init.headers as Record<string, string>) },
      body: (init.body as ArrayBuffer | undefined) || undefined,
    });
    return makeResponse(head, body, init.method);
  } catch (e) {
    console.info(`[Reflashed] ${url}: ${errorText(e)}`);
    throw error;
  }
}
