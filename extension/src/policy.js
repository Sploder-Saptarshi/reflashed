// Cross-origin loads for movies, done by the extension because Flash needed no CORS headers. The page asks, and pages are not to be trusted:
// without this file's rules any page could read any other site through the extension. What a page gets is what Flash Player gave a movie:
//   - never the visitor's cookies or logins (except for a movie opened by its address in player.html, at its own site: sender.own);
//   - pictures, sound, video and movies from anywhere (Flash displayed them without asking);
//   - other files only from a site a movie of this page came from, or whose crossdomain.xml lets the page's site read them;
//   - nothing from this computer or the local network, unless the page itself is there.
const Policy = (() => {
  const isPrivate = (host) => {
    const h = host.toLowerCase().replace(/^\[|\]$/g, '').replace(/\.$/, '');
    if (h.includes(':')) { const m = /^(?:::ffff:)([0-9a-f]+):([0-9a-f]+)$/.exec(h); if (m) { const a = parseInt(m[1], 16), b = parseInt(m[2], 16); return isPrivate([a >> 8, a & 255, b >> 8, b & 255].join('.')); } return h === '::' || h === '::1' || /^f[cde]/.test(h) || /^64:ff9b:/.test(h); }
    const v4 = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(h);
    if (v4) { const [a, b] = [+v4[1], +v4[2]]; return a === 0 || a === 10 || a === 127 || (a === 169 && b === 254) || (a === 172 && b >= 16 && b < 32) || (a === 192 && b === 168) || (a === 100 && b >= 64 && b < 128) || a >= 224; }
    return !h.includes('.') || /\.(localhost|local|internal|intranet|lan|home|corp|arpa)$/.test(h);
  };
  // the first bytes of what Flash shows without a policy file: SWF, FLV, MP4, MP3, GIF, PNG, JPEG
  const isMedia = (b) => {
    const s = String.fromCharCode(...b.subarray(0, 12));
    return /^([FCZ]WS|GIF8|\x89PNG|\xff\xd8\xff|FLV\x01|ID3)/.test(s) || s.slice(4, 8) === 'ftyp' || (b[0] === 0xff && (b[1] & 0xe0) === 0xe0 && (b[1] & 6) !== 0);
  };
  const isSwf = (b) => /^[FCZ]WS/.test(String.fromCharCode(b[0], b[1], b[2]));
  // crossdomain.xml: <allow-access-from domain="*.site.com" secure="false"/>; a file for https needs an https page unless secure="false"
  const grants = (xml, page, from) => {
    if (!/<cross-domain-policy/i.test(xml)) return false;
    for (const m of xml.replace(/<!--[\s\S]*?-->/g, '').matchAll(/<allow-access-from\s([^>]*)>/gi)) {
      const at = (n) => { const a = new RegExp(`(?:^|\\s)${n}\\s*=\\s*["']([^"']*)["']`, 'i').exec(m[1]); return a ? a[1].trim().toLowerCase() : null; }, d = at('domain');
      if (!d || (from.protocol === 'https:' && page.protocol !== 'https:' && at('secure') !== 'false')) continue;
      if (d === '*' || d === page.hostname || (d.startsWith('*.') && (page.hostname === d.slice(2) || page.hostname.endsWith(d.slice(1))))) return true;
    }
    return false;
  };
  const files = new Map();   // origin -> { at, xml }
  const policyFile = async (origin) => {
    const c = files.get(origin); if (c && Date.now() - c.at < 300000) return c.xml;
    let xml = ''; try { const r = await fetch(origin + '/crossdomain.xml', { credentials: 'omit' }); if (r.ok && new URL(r.url).origin === origin) xml = (await r.text()).slice(0, 100000); } catch (e) { /* none */ }
    files.set(origin, { at: Date.now(), xml }); return xml;
  };
  // sites a movie of this document came from, by the extension's own fetches
  const key = (s) => 'swf:' + s.tab.id + ':' + (s.documentId || s.frameId + ' ' + (s.origin || pageOf(s).origin));
  const area = () => chrome.storage.session;
  const movies = async (s) => { const k = key(s); return (await area().get({ [k]: [] }))[k]; };
  const addMovie = async (s, origin) => { const l = await movies(s); if (!l.includes(origin)) await area().set({ [key(s)]: [...l, origin].slice(-20) }); };
  const b64 = (b) => { let s = ''; for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000)); return btoa(s); };

  // a sandboxed frame has no origin and gets no site's rights
  const pageOf = (s) => new URL(s.origin === 'null' ? 'about:blank' : s.origin || s.url || 'about:blank');

  async function serve(q, sender, send) {
    const u = new URL(q.url), page = pageOf(sender), method = String(q.method || 'GET').toUpperCase();
    if (!/^https?:$/.test(u.protocol) || !/^(GET|HEAD|POST)$/.test(method)) throw new Error('not allowed');
    const near = page.hostname && isPrivate(page.hostname);
    if (isPrivate(u.hostname) && !near) throw new Error('a page may not reach this computer or its network');
    const mayRead = async (at) => at.origin === page.origin || (await movies(sender)).includes(at.origin) || grants(await policyFile(at.origin), page, at);
    const full = await mayRead(u); if (!full && method !== 'GET') throw new Error('no policy file');
    const headers = {}; for (const [k, v] of Object.entries(q.headers || {})) if (/^(range|content-type|accept|accept-language)$/i.test(k) || (full && !/^(cookie|authorization|host|origin|referer|proxy-|sec-)/i.test(k))) headers[k] = v;
    const r = await fetch(u.href, { method, headers, body: method === 'POST' && q.body ? Uint8Array.from(atob(q.body), (c) => c.charCodeAt(0)) : undefined, credentials: sender.own && u.origin === page.origin ? 'include' : 'omit', redirect: 'follow' });
    const end = new URL(r.url || u.href); if (isPrivate(end.hostname) && !near) throw new Error('a page may not reach this computer or its network');
    let ok = (full && end.origin === u.origin) || (end.origin !== u.origin && await mayRead(end)) || /^\/crossdomain\.xml$/i.test(end.pathname), sent = false, head = new Uint8Array(0), first = true;
    const start = () => { sent = true; send({ status: r.status, url: r.url, headers: [...r.headers].filter(([k]) => !/^set-cookie/i.test(k)) }); };
    const out = (b) => { for (let i = 0; i < b.length; i += 0x60000) send({ b: b64(b.subarray(i, i + 0x60000)) }); };
    const rd = r.body && method !== 'HEAD' ? r.body.getReader() : null;
    for (;;) {
      const { done, value } = rd ? await rd.read() : { done: true };
      if (first && value) { const n = new Uint8Array(head.length + value.length); n.set(head); n.set(value, head.length); head = n; }
      if (first && (done || head.length >= 12)) {
        first = false; const media = r.ok && isMedia(head); if (media && isSwf(head)) await addMovie(sender, end.origin);
        ok = ok || media || (!r.ok && !head.length); if (!ok && r.ok) { if (rd) rd.cancel(); throw new Error('no policy file at ' + end.origin); }
        start(); if (ok) out(head);   // an error page without a policy file: its status only
        else if (rd) rd.cancel(); if (!ok) break;
      } else if (!first && value) out(value);
      if (done) break;
    }
    if (!sent) start(); send({ end: true });
  }
  return { serve, isPrivate, isMedia, grants };
})();
if (typeof module !== 'undefined') module.exports = Policy;
