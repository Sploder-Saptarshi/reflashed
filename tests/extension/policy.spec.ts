// What a page may read through the extension (extension/src/policy.ts), in Node, with a made-up web.

import { expect, test } from '@playwright/test';
import type { FetchHead, FetchRequest } from '../../extension/src/messages';
import { isPrivate, serveFetch } from '../../extension/src/policy';

const WEB: Record<string, string | { redirect: string }> = {
  'https://a.com/movie.swf': 'CWS movie movie',
  'https://a.com/data.xml': '<data/> of a.com',
  'https://b.com/data.xml': '<data/> of b.com',
  'https://b.com/crossdomain.xml':
    '<cross-domain-policy><allow-access-from domain="*.site.com"/></cross-domain-policy>',
  'https://c.com/picture.png': '\x89PNG 0123456789',
  'http://192.168.1.1/admin': 'router',
  'https://evil.com/redirect': { redirect: 'http://10.0.0.1/movie.swf' },
  'http://10.0.0.1/movie.swf': 'CWS secret secret',
};

const PAGE = 'https://www.site.com';

let sent: { url: string; init: RequestInit }[] = [];

test.beforeEach(() => {
  sent = [];
  const stored: Record<string, unknown> = {};
  const session = {
    get: async (defaults: object) => ({ ...defaults, ...stored }),
    set: async (values: object) => void Object.assign(stored, values),
  };

  const fakeFetch = async (url: string, init: RequestInit) => {
    sent.push({ url, init });
    let found = WEB[url];
    if (typeof found === 'object') {
      url = found.redirect;
      found = WEB[url];
    }

    const response = found
      ? new Response(Uint8Array.from(found as string, (c) => c.charCodeAt(0)))
      : new Response('an error page of some length', { status: 404 });
    Object.defineProperty(response, 'url', { value: url });
    return response;
  };

  Object.assign(globalThis, { chrome: { storage: { session } }, fetch: fakeFetch });
});

interface Asker extends Partial<FetchRequest> {
  page?: string;
  tab?: number;
}

/** The answer's status and text, or 'refused'. */
async function get(url: string, { page = PAGE, tab = 1, ...request }: Asker = {}): Promise<string> {
  let status = 0;
  let text = '';
  try {
    await serveFetch(
      { url, ...request },
      { origin: page, tab: { id: tab }, documentId: page + tab },
      (part) => {
        if ('status' in part) {
          ({ status } = part as FetchHead);
        } else if ('bytes' in part) {
          text += atob(part.bytes);
        }
      },
    );
  } catch {
    return 'refused';
  }

  return `${status} ${text}`;
}

test("data: from the movie's own site, once there is a movie", async () => {
  expect(await get('https://a.com/data.xml')).toBe('refused');

  expect(await get('https://a.com/movie.swf')).toBe('200 CWS movie movie');
  expect(await get('https://a.com/data.xml')).toBe('200 <data/> of a.com');
  expect(await get('https://a.com/data.xml', { tab: 2 }), 'not for another tab').toBe('refused');
});

test('data: where crossdomain.xml lets the page', async () => {
  const url = 'https://b.com/data.xml';
  expect(await get(url)).toBe('200 <data/> of b.com');
  expect(await get(url, { page: 'https://other.com' })).toBe('refused');
  expect(await get(url, { page: 'http://www.site.com' }), 'an https policy for an http page').toBe('refused');
  expect(await get(url, { page: 'null' }), 'a sandboxed frame').toBe('refused');
});

test('pictures from anywhere', async () => {
  expect(await get('https://c.com/picture.png')).toMatch(/^200 \x89PN/);
});

test('nothing from the local network, nor from files', async () => {
  expect(await get('http://192.168.1.1/admin')).toBe('refused');
  expect(await get('https://evil.com/redirect')).toBe('refused');
  expect(await get('file:///etc/passwd')).toBe('refused');
});

test('methods', async () => {
  expect(await get('https://b.com/data.xml', { method: 'PUT' })).toBe('refused');
  expect(await get('https://c.com/picture.png', { method: 'POST' }), 'POST needs a policy file').toBe(
    'refused',
  );
});

test('of an error page only its status', async () => {
  expect(await get('https://d.com/missing')).toBe('404 ');
});

test("never the visitor's logins", async () => {
  await get('https://b.com/data.xml', { headers: { Cookie: 'a', Authorization: 'b', 'X-Own': 'c' } });
  const { init } = sent.at(-1)!;
  expect(init.credentials).toBe('omit');
  expect(init.headers).toEqual({ 'X-Own': 'c' });
});

test('which hosts are private', () => {
  const hostOf = (host: string) => new URL('http://' + host).hostname;
  for (const host of [
    'localhost',
    'localhost.',
    '0.0.0.0',
    '127.0.0.1',
    '2130706433',
    '10.1.2.3',
    '172.20.0.1',
    '192.168.0.1',
    '169.254.169.254',
    '[::1]',
    '[fd00::1]',
    '[::ffff:7f00:1]',
    'nas',
    'printer.local',
  ]) {
    expect(isPrivate(hostOf(host)), host).toBe(true);
  }

  for (const host of ['example.com', '8.8.8.8', '172.32.0.1', '[2606:4700::1111]']) {
    expect(isPrivate(hostOf(host)), host).toBe(false);
  }
});
