// Cross-origin loads for movies, done by the extension because Flash needed no CORS headers. The page asks, and pages
// are not to be trusted: without the rules here any page could read any other site through the extension. What a page
// gets is what Flash Player gave a movie:
//
// - never the visitor's cookies or logins (except for a movie opened by its address in player.html, at its own site);
// - pictures, sound, video and movies from anywhere (Flash displayed them without asking);
// - other files only from a site a movie of this page came from, or whose crossdomain.xml lets the page's site read
//   them;
// - nothing from this computer or the local network, unless the page itself is there.

import { fromBase64, toBase64 } from '../../src/common/base64';
import type { PageFetchAnswer } from './channel';
import { collectParts, type FetchPart, type FetchRequest } from './messages';

/** How the rules reach the web: the extension's way, or a userscript manager's. */
export interface Access {
  /** Without the rights and limits of any page. */
  fetch(url: string, init: RequestInit): Promise<Response>;
  /** The sites that a document's movies came from. */
  movieSites(document: string): Promise<string[]>;
  setMovieSites(document: string, sites: string[]): Promise<void>;
}

const EXTENSION: Access = {
  fetch: (url, init) => fetch(url, init),
  movieSites: async (document) => {
    const stored = await chrome.storage.session.get({ [document]: [] });
    return stored[document] as string[];
  },
  setMovieSites: (document, sites) => chrome.storage.session.set({ [document]: sites }),
};

/** Who asks: a chrome.runtime.MessageSender, or the extension's own player page for a movie. */
export interface Requester {
  origin?: string;
  url?: string;
  tab?: { id?: number | string };
  frameId?: number;
  documentId?: string;
  /** The movie was opened by its address: at its own site it has the visitor's cookies. */
  own?: boolean;
}

export function isPrivate(host: string): boolean {
  const name = host
    .toLowerCase()
    .replace(/^\[|\]$/g, '')
    .replace(/\.$/, '');

  if (name.includes(':')) {
    const mapped = /^(?:::ffff:)([0-9a-f]+):([0-9a-f]+)$/.exec(name);
    if (mapped) {
      const high = parseInt(mapped[1], 16);
      const low = parseInt(mapped[2], 16);
      return isPrivate([high >> 8, high & 255, low >> 8, low & 255].join('.'));
    }

    return name === '::' || name === '::1' || /^f[cde]/.test(name) || /^64:ff9b:/.test(name);
  }

  const v4 = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(name);
  if (v4) {
    const [a, b] = [+v4[1], +v4[2]];
    return (
      a === 0 ||
      a === 10 ||
      a === 127 ||
      (a === 169 && b === 254) ||
      (a === 172 && b >= 16 && b < 32) ||
      (a === 192 && b === 168) ||
      (a === 100 && b >= 64 && b < 128) ||
      a >= 224
    );
  }

  return !name.includes('.') || /\.(localhost|local|internal|intranet|lan|home|corp|arpa)$/.test(name);
}

const isSwf = (bytes: Uint8Array) => /^[FCZ]WS/.test(String.fromCharCode(...bytes.subarray(0, 3)));

/** By its first bytes, what Flash shows without a policy file: SWF, FLV, MP4, MP3, GIF, PNG or JPEG. */
function isMedia(bytes: Uint8Array): boolean {
  const start = String.fromCharCode(...bytes.subarray(0, 12));
  return (
    /^([FCZ]WS|GIF8|\x89PNG|\xff\xd8\xff|ID3)/.test(start) ||
    start.startsWith('FLV\x01') ||
    start.slice(4, 8) === 'ftyp' ||
    (bytes[0] === 0xff && (bytes[1] & 0xe0) === 0xe0 && (bytes[1] & 6) !== 0)
  );
}

/**
 * Whether a crossdomain.xml at `from` lets `page` read: <allow-access-from domain="*.site.com" secure="false"/>. A file
 * on an https: site needs an https: page unless secure="false".
 */
function grants(xml: string, page: URL, from: URL): boolean {
  if (!/<cross-domain-policy/i.test(xml)) {
    return false;
  }

  for (const [, attributes] of xml
    .replace(/<!--[\s\S]*?-->/g, '')
    .matchAll(/<allow-access-from\s([^>]*)>/gi)) {
    const attribute = (name: string) =>
      new RegExp(`(?:^|\\s)${name}\\s*=\\s*["']([^"']*)["']`, 'i').exec(attributes)?.[1].trim().toLowerCase();

    const domain = attribute('domain');
    if (
      !domain ||
      (from.protocol === 'https:' && page.protocol !== 'https:' && attribute('secure') !== 'false')
    ) {
      continue;
    }

    if (
      domain === '*' ||
      domain === page.hostname ||
      (domain.startsWith('*.') &&
        (page.hostname === domain.slice(2) || page.hostname.endsWith(domain.slice(1))))
    ) {
      return true;
    }
  }

  return false;
}

const POLICY_FILE_LIFE_MS = 300_000;
const policyFiles = new Map<string, { at: number; xml: string }>();

async function policyFile(origin: string, access: Access): Promise<string> {
  const known = policyFiles.get(origin);
  if (known && Date.now() - known.at < POLICY_FILE_LIFE_MS) {
    return known.xml;
  }

  let xml = '';
  try {
    const response = await access.fetch(origin + '/crossdomain.xml', { credentials: 'omit' });
    if (response.ok && new URL(response.url).origin === origin) {
      xml = (await response.text()).slice(0, 100_000);
    }
  } catch {
    // none
  }

  // those out of date would be asked for again: they only take room
  for (const [site, file] of policyFiles) {
    if (Date.now() - file.at >= POLICY_FILE_LIFE_MS) {
      policyFiles.delete(site);
    }
  }

  policyFiles.set(origin, { at: Date.now(), xml });
  return xml;
}

/** A sandboxed frame has no origin and gets no site's rights. */
const pageOf = (from: Requester) =>
  new URL(from.origin === 'null' ? 'about:blank' : from.origin || from.url || 'about:blank');

// ---- the sites a movie of a document came from, by the extension's own fetches

const documentKey = (from: Requester) =>
  `swf:${from.tab?.id}:${from.documentId || `${from.frameId} ${from.origin || pageOf(from).origin}`}`;

async function addMovieSite(document: string, origin: string, access: Access): Promise<void> {
  const sites = await access.movieSites(document);
  if (!sites.includes(origin)) {
    await access.setMovieSites(document, [...sites, origin].slice(-20));
  }
}

const PIECE = 0x60000;
const NEAR_ONLY = 'a page may not reach this computer or its network';

/**
 * Does a movie's request for `from`, if the rules allow it, and sends the answer in parts. Throws where they do not.
 */
export async function serveFetch(
  request: FetchRequest,
  from: Requester,
  send: (part: FetchPart) => void,
  access = EXTENSION,
): Promise<void> {
  const document = documentKey(from);
  const url = new URL(request.url);
  const page = pageOf(from);
  const method = String(request.method || 'GET').toUpperCase();
  if (!/^https?:$/.test(url.protocol) || !/^(GET|HEAD|POST)$/.test(method)) {
    throw new Error('not allowed');
  }

  const pageIsNear = page.hostname && isPrivate(page.hostname);
  if (isPrivate(url.hostname) && !pageIsNear) {
    throw new Error(NEAR_ONLY);
  }

  const mayRead = async (at: URL) =>
    at.origin === page.origin ||
    (await access.movieSites(document)).includes(at.origin) ||
    grants(await policyFile(at.origin, access), page, at);

  const readable = await mayRead(url);
  if (!readable && method !== 'GET') {
    throw new Error('no policy file');
  }

  const headers: Record<string, string> = {};
  for (const [name, value] of Object.entries(request.headers || {})) {
    if (
      /^(range|content-type|accept|accept-language)$/i.test(name) ||
      (readable && !/^(cookie|authorization|host|origin|referer|proxy-|sec-)/i.test(name))
    ) {
      headers[name] = value;
    }
  }

  const response = await access.fetch(url.href, {
    method,
    headers,
    body: method === 'POST' && request.body ? fromBase64(request.body) : undefined,
    credentials: from.own && url.origin === page.origin ? 'include' : 'omit',
    redirect: 'follow',
  });

  // after redirects
  const end = new URL(response.url || url.href);
  if (isPrivate(end.hostname) && !pageIsNear) {
    throw new Error(NEAR_ONLY);
  }

  const sendHead = () =>
    send({
      status: response.status,
      url: response.url,
      headers: [...response.headers].filter(([name]) => !/^set-cookie/i.test(name)),
    });

  const sendBytes = (bytes: Uint8Array) => {
    for (let i = 0; i < bytes.length; i += PIECE) {
      send({ bytes: toBase64(bytes.subarray(i, i + PIECE)) });
    }
  };

  const reader = response.body && method !== 'HEAD' ? response.body.getReader() : null;
  const start = await readStart(reader);
  const media = response.ok && isMedia(start.bytes);
  if (media && isSwf(start.bytes)) {
    await addMovieSite(document, end.origin, access);
  }

  const allowed =
    (readable && end.origin === url.origin) ||
    (end.origin !== url.origin && (await mayRead(end))) ||
    /^\/crossdomain\.xml$/i.test(end.pathname) ||
    media ||
    (!response.ok && !start.bytes.length);

  if (!allowed) {
    void reader?.cancel();
    if (response.ok) {
      throw new Error('no policy file at ' + end.origin);
    }
  }

  // of an error page without a policy file: its status only
  sendHead();
  if (allowed) {
    sendBytes(start.bytes);
    while (reader && !start.done) {
      const { done, value } = await reader.read();
      if (value) {
        sendBytes(value);
      }

      if (done) {
        break;
      }
    }
  }

  send({ end: true });
}

/** The same with the answer in one piece. */
export async function fetchByRules(
  request: FetchRequest,
  from: Requester,
  access?: Access,
): Promise<PageFetchAnswer> {
  const parts = collectParts();
  await serveFetch(request, from, parts.add, access);
  return parts.answer();
}

/** An answer's first bytes: enough to know a file's type by, or all there are. */
async function readStart(reader: ReadableStreamDefaultReader<Uint8Array> | null) {
  let bytes = new Uint8Array(0);
  while (reader && bytes.length < 12) {
    const { done, value } = await reader.read();
    if (done) {
      return { bytes, done: true };
    }

    const joined = new Uint8Array(bytes.length + value.length);
    joined.set(bytes);
    joined.set(value, bytes.length);
    bytes = joined;
  }

  return { bytes, done: !reader };
}
