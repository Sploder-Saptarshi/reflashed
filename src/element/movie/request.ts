// Getting a movie's file: where the request goes, how, and reading the answer.

import { extension } from '../options/config';
import type { ReflashedPlayer } from '../player-element';
import { type Download, PROGRESS_INTERVAL_MS } from '../runtime';

/** A movie's file name, safe for the player's file system. */
export function movieName(url: URL): string {
  const name = (url.pathname.split('/').pop() || 'movie.swf').replace(/[^\w.-]/g, '_');
  return /\.swf$/i.test(name) ? name : name + '.swf';
}

/** Requests of ours go through the option `fetch`, the extension or the browser. */
export function request(player: ReflashedPlayer, url: string): Promise<Response> {
  const own = player.option('fetch');
  if (typeof own === 'function') {
    return own(url);
  }

  return extension ? extension.fetch(url) : fetch(url);
}

/** The address after the option `urlRewrites`. */
function rewrite(player: ReflashedPlayer, url: string): string {
  const rewrites = player.option('urlRewrites');
  if (typeof rewrites === 'function') {
    url = rewrites(url) || url;
  } else if (Array.isArray(rewrites)) {
    const rule = rewrites.find(([from]) => (typeof from === 'string' ? url.includes(from) : from.test(url)));

    if (rule) {
      url = url.replace(rule[0], rule[1]);
    }
  }

  return url;
}

/** What a movie gets for an address that it asks for or links to, where it is to see the page's rewriting. */
export function shownAddress(player: ReflashedPlayer, url: string): string {
  if (!player.option('urlRewrites') || !player.option('showRewrites')) {
    return url;
  }

  try {
    const base = new URL(player.option('baseUrl') || '', document.baseURI).href;
    return new URL(rewrite(player, new URL(url, base).href), base).href;
  } catch {
    return url; // not an address
  }
}

/** Where a request really goes: the options `urlRewrites` and `upgradeToHttps`. */
export function rewriteAddress(player: ReflashedPlayer, url: string): string {
  if (!player.option('showRewrites')) {
    url = rewrite(player, url);
  }

  const upgrade =
    location.protocol === 'https:' &&
    /^http:/i.test(url) &&
    player.option('upgradeToHttps') !== false &&
    !/^http:\/\/(localhost|127\.0\.0\.1|\[::1\])[:/]/i.test(url);

  return upgrade ? 'https:' + url.slice(5) : url;
}

/** Reads into one array: two copies of a big movie are a lot. */
export async function readBody(
  response: Response,
  progress: Download,
  onProgress: () => void,
): Promise<Uint8Array> {
  const compressed = response.headers.get('content-encoding');
  if (!compressed) {
    progress.total = +(response.headers.get('content-length') ?? 0) || 0;
  }

  const reader = response.body!.getReader();
  let bytes = new Uint8Array(progress.total || 65536);
  let length = 0;
  let shownAt = 0;

  for (;;) {
    const { done, value } = await reader.read();
    if (done) {
      break;
    }

    if (length + value.length > bytes.length) {
      const larger = new Uint8Array(Math.max(2 * bytes.length, length + value.length));
      larger.set(bytes.subarray(0, length));
      bytes = larger;
    }

    bytes.set(value, length);
    length += value.length;
    progress.loaded = length;
    if (performance.now() - shownAt > PROGRESS_INTERVAL_MS) {
      shownAt = performance.now();
      onProgress();
    }
  }

  return length === bytes.length ? bytes : bytes.slice(0, length);
}
