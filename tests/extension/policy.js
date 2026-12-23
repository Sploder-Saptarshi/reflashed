// What a page may read through the extension (extension/src/policy.js): node tools/tests/extension/policy.js
const P = require('../../../extension/src/policy.js'),
  enc = (s) => new TextEncoder().encode(s);
const NET = {
  'https://a.com/m.swf': 'CWS movie movie',
  'https://a.com/data.xml': '<data/> of a.com',
  'https://b.com/data.xml': '<data/> of b.com',
  'https://b.com/crossdomain.xml':
    '<cross-domain-policy><allow-access-from domain="*.site.com"/></cross-domain-policy>',
  'https://c.com/p.png': '\x89PNG 0123456789',
  'http://192.168.1.1/admin': 'router',
  'https://evil.com/r': ['http://10.0.0.1/x'],
  'http://10.0.0.1/x': 'CWS secret secret',
  'https://a.com/err': 404,
};
let sent;
const store = {};
global.chrome = {
  storage: { session: { get: async (d) => ({ ...d, ...store }), set: async (o) => Object.assign(store, o) } },
};
global.fetch = async (u, init) => {
  sent.push([u, init]);
  let v = NET[u];
  if (Array.isArray(v)) {
    u = v[0];
    v = NET[u];
  }
  const st = v === undefined || v === 404 ? 404 : 200,
    r = new Response(
      st === 200 ? Uint8Array.from(v, (c) => c.charCodeAt(0)) : 'an error page of some length',
      { status: st, headers: { 'content-type': 'x/y' } },
    );
  Object.defineProperty(r, 'url', { value: u });
  return r;
};
const get = async (url, page = 'https://www.site.com', more = {}, tab = 1) => {
  sent = [];
  const out = [];
  try {
    await P.serve({ url, ...more }, { origin: page, tab: { id: tab }, documentId: page + tab }, (m) =>
      out.push(m),
    );
  } catch (e) {
    return 'refused';
  }
  return (
    out[0].status +
    ' ' +
    out
      .filter((m) => m.b)
      .map((m) => atob(m.b))
      .join('')
  );
};
let bad = 0;
const eq = (n, a, b) => {
  if (a !== b) bad++;
  console.log((a === b ? 'ok   ' : 'FAIL ') + n + (a === b ? '' : ': ' + a + ' / ' + b));
};
(async () => {
  eq('data without a policy file', await get('https://a.com/data.xml'), 'refused');
  eq('a movie', await get('https://a.com/m.swf'), '200 CWS movie movie');
  eq('no cookies', sent[0][1].credentials, 'omit');
  eq("data from the movie's own site", await get('https://a.com/data.xml'), '200 <data/> of a.com');
  eq('not for another tab', await get('https://a.com/data.xml', undefined, {}, 2), 'refused');
  eq('crossdomain.xml grants', await get('https://b.com/data.xml'), '200 <data/> of b.com');
  eq('and does not', await get('https://b.com/data.xml', 'https://other.com'), 'refused');
  eq('https policy for an http page', await get('https://b.com/data.xml', 'http://www.site.com'), 'refused');
  eq('picture', (await get('https://c.com/p.png')).slice(0, 7), '200 \x89PN');
  eq('router', await get('http://192.168.1.1/admin'), 'refused');
  eq('redirect inside', await get('https://evil.com/r'), 'refused');
  eq('file: address', await get('file:///etc/passwd'), 'refused');
  eq('PUT', await get('https://b.com/data.xml', undefined, { method: 'PUT' }), 'refused');
  eq('POST without policy', await get('https://c.com/p.png', undefined, { method: 'POST' }), 'refused');
  eq('sandboxed frame', await get('https://b.com/data.xml', 'null'), 'refused');
  eq('missing file: status only', await get('https://d.com/none'), '404 ');
  await get('https://b.com/data.xml', undefined, {
    headers: { Cookie: 'a', Authorization: 'b', 'X-Own': 'c' },
  });
  eq('headers', JSON.stringify(sent.at(-1)[1].headers), '{"X-Own":"c"}');
  for (const h of [
    'localhost',
    '127.0.0.1',
    '10.1.2.3',
    '172.20.0.1',
    '192.168.0.1',
    '169.254.169.254',
    '[::1]',
    '[fd00::1]',
    '[::ffff:7f00:1]',
    'nas',
    'printer.local',
    '0.0.0.0',
    'localhost.',
    '2130706433',
  ])
    eq('private ' + h, P.isPrivate(new URL('http://' + h).hostname), true);
  for (const h of ['example.com', '8.8.8.8', '172.32.0.1', '[2606:4700::1111]'])
    eq('public ' + h, P.isPrivate(new URL('http://' + h).hostname), false);
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
