// Isolated world: page.js (the page's own world) asks through DOM events whose name only the two know. They meet at document_start, before any
// script of the page runs. Compiling happens here because a page's Content-Security-Policy may forbid WebAssembly; the event is
// synchronous, so the ActionScript JIT gets its module at once.
(() => {
  const D = document, chan = 'rf' + [...crypto.getRandomValues(new Uint8Array(16))].map((b) => b.toString(16).padStart(2, '0')).join('');
  const share = (x) => (typeof cloneInto === 'function' ? cloneInto(x, window) : x);   // Firefox: the page may not read our objects
  const tell = (d) => D.dispatchEvent(new CustomEvent(chan + 'a', { detail: share(d) }));
  const url = (n) => chrome.runtime.getURL('player/assets/' + n);
  const gone = () => { if (!chrome.runtime || !chrome.runtime.id) throw new Error('the extension was updated: reload the page'); };
  const msg = async (m) => { gone(); const r = await chrome.runtime.sendMessage(m); if (r && r.error) throw new Error(r.error); return r; };
  const sync = {
    compile: (d) => new WebAssembly.Module(d.bytes),
    asset: (d) => { const r = new XMLHttpRequest(); r.open('GET', url(d.name), false); r.overrideMimeType('text/plain; charset=x-user-defined'); r.send(); const t = r.responseText, b = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) b[i] = t.charCodeAt(i); return b; },
  };
  const b64 = (b) => { let s = ''; for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000)); return btoa(s); };
  // Global Settings opens the extension's page, but only for the visitor: a movie or a page can ask for it without a click
  let input = -1e9; for (const t of ['pointerdown', 'pointerup', 'keydown']) window.addEventListener(t, (e) => { if (e.isTrusted) input = performance.now(); }, true);
  const later = {
    options: async () => { if (performance.now() - input > 5000) throw new Error('only after a click or a key'); input = -1e9; return msg({ t: 'options' }); },
    settings: async () => { const s = await chrome.storage.sync.get({ opts: {} }); return s.opts; },
    player: async () => {
      const { scripts } = await msg({ t: 'player' });   // Firefox before 128: by elements, one after the other (legacy.js)
      for (const n of scripts || []) await new Promise((ok, no) => { const s = D.createElement('script'); s.src = chrome.runtime.getURL(n); s.onload = () => { s.remove(); ok(); }; s.onerror = () => no(new Error('Could not load ' + n)); (D.head || D.documentElement).append(s); });
      return true;
    },
    asset: async (d) => { gone(); const r = await fetch(url(d.name)); if (!r.ok) throw new Error(d.name + ': HTTP ' + r.status); return r.arrayBuffer(); },
    module: async (d) => { gone(); const r = await fetch(url(d.name)); if (!r.ok) throw new Error(d.name + ': HTTP ' + r.status); return WebAssembly.compile(await r.arrayBuffer()); },
    page: async (d) => chrome.runtime.getURL('player.html') + '#' + encodeURIComponent(d.hash),
    fetch: (d) => new Promise((ok, no) => {
      gone(); const port = chrome.runtime.connect({ name: 'fetch' }), parts = []; let head = null;
      port.onDisconnect.addListener(() => no(new Error('fetch failed')));
      port.onMessage.addListener((m) => {
        if (m.error) { no(new Error(m.error)); port.disconnect(); } else if (m.b) parts.push(Uint8Array.from(atob(m.b), (c) => c.charCodeAt(0))); else if (m.end) { port.disconnect();
          const n = parts.reduce((a, p) => a + p.length, 0), b = new Uint8Array(n); let o = 0; for (const p of parts) { b.set(p, o); o += p.length; } ok({ ...head, body: b.buffer }); } else head = m; });
      port.postMessage({ url: d.url, method: d.method, headers: d.headers, body: d.body ? b64(new Uint8Array(d.body)) : undefined, opaque: self.origin === 'null' });   // opaque: Firefox before 126 does not tell the background
    }),
  };
  D.addEventListener(chan + 'q', (e) => {
    const d = e.detail; if (!d) return;
    if (d.sync) { try { tell({ id: d.id, value: sync[d.op](d) }); } catch (x) { tell({ id: d.id, error: String(x.message || x) }); } return; }
    Promise.resolve().then(() => later[d.op](d)).then((value) => tell({ id: d.id, value }), (x) => tell({ id: d.id, error: String((x && x.message) || x) }));
  });
  const hello = () => D.dispatchEvent(new CustomEvent('reflashed-hi', { detail: chan }));
  D.addEventListener('reflashed-hello', hello, { once: true }); hello();
})();
