// The page's own world, before any of its scripts: gives the player (reflashed.js, next in the manifest's order) its glue, and stands in for
// Ruffle, whether the site brings its own copy or the visitor also has Ruffle's extension.
(() => {
  const D = document, on = D.addEventListener.bind(D), off = D.removeEventListener.bind(D), send = D.dispatchEvent.bind(D), CE = CustomEvent, fetch0 = window.fetch, nativeFetch = fetch0.bind(window);
  const Mod = WebAssembly.Module;
  let chan = null, ids = 0, met; const wait = new Map(), here = new Promise((ok) => { met = ok; });
  const hi = (e) => { if (typeof e.detail !== 'string') return; chan = e.detail; off('reflashed-hi', hi);
    on(chan + 'a', (x) => { const d = x.detail, w = d && wait.get(d.id); if (!w) return; wait.delete(d.id); if (d.error !== undefined) w[1](new Error(d.error)); else w[0](d.value); }); met(); };
  on('reflashed-hi', hi); send(new CE('reflashed-hello'));
  const ask = async (op, d) => { await here; return new Promise((ok, no) => { const id = ++ids; wait.set(id, [ok, no]); send(new CE(chan + 'q', { detail: { ...d, op, id } })); }); };
  const askNow = (op, d) => { const id = ++ids; let v, x = new Error('the extension does not answer'); wait.set(id, [(r) => { v = r; x = null; }, (e) => { x = e; }]); send(new CE(chan + 'q', { detail: { ...d, op, id, sync: true } })); wait.delete(id); if (x) throw x; return v; };

  let blocked = null;   // the page's Content-Security-Policy forbids WebAssembly
  const sameOrigin = (u) => new URL(u, location.href).origin === location.origin;
  const denied = (e) => /unsafe-eval|Content.Security|CSP|by embedder/i.test(e.message);
  const module = async (name) => {
    if (!blocked) try { return await WebAssembly.compile(await ask('asset', { name })); } catch (e) { if (!denied(e)) throw e; blocked = true; }
    return ask('module', { name });
  };
  const EMPTY = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0]);
  // Chrome lets the bridge compile for a page whose policy forbids it. Firefox keeps the bridge's modules from the page, so there the movie
  // plays in a frame of the extension's own page (player.js), without ExternalInterface
  const frame = async (el, url) => {
    if (blocked === null) try { new Mod(EMPTY); blocked = false; } catch (e) { if (!denied(e)) throw e; blocked = true; }
    if (!blocked) return false; await here; try { new WebAssembly.Instance(askNow('compile', { bytes: EMPTY })); return false; } catch (e) { /* Firefox */ }
    const f = D.createElement('iframe'), set = {}; for (const k of ['autoplay', 'volume', 'quality', 'baseUrl', 'storage', 'socketProxy', 'openUrl']) { const v = el.option(k); if (v !== undefined && typeof v !== 'function' && typeof v !== 'object') set[k] = v; }
    f.allow = 'autoplay; fullscreen; camera; microphone'; f.style.cssText = 'position:absolute;inset:0;width:100%;height:100%;border:0';
    f.src = await ask('page', { hash: JSON.stringify({ url, params: el.params, set: { baseUrl: D.baseURI, ...set } }) });
    el._overlay(null); el.shadowRoot.querySelector('.stage').append(f); await new Promise((ok) => { f.onload = ok; }); el._set('running', url); return true;
  };
  const host = {
    user: {}, ready: null,
    scripts: () => ask('player'), asset: (name) => ask('asset', { name }), assetSync: (name) => askNow('asset', { name }), module, frame, settings: () => ask('options'),
    compile: (bytes) => { if (!blocked) try { return new Mod(bytes); } catch (e) { if (!denied(e)) throw e; blocked = true; } return askNow('compile', { bytes }); },
    hooked: () => window.fetch !== fetch0,
    // through the page's own fetch where it put one there (archives that keep a movie's files in a zip do), with a Request, as Ruffle; then
    // as the page first (its cookies, its CORS rights), then without cookies, then the extension, by Flash's own rules (policy.js)
    fetch: async (url, init = {}) => {
      const get = !init.method || /^(GET|HEAD)$/i.test(init.method); let err;
      if (host.hooked()) for (const more of get && init.credentials === 'include' ? [{}, { credentials: 'omit' }] : [{}]) try { return await window.fetch(new Request(new URL(url, D.baseURI), { ...init, ...more })); } catch (e) { err = e; }
      if (!err || get) try { return await nativeFetch(url, init); } catch (e) { err = e; }
      if (sameOrigin(url) && !/^https?:/.test(location.protocol)) throw err;
      if (get && init.credentials === 'include') try { return await nativeFetch(url, { ...init, credentials: 'omit' }); } catch (e) { /* on */ }
      let r; try { r = await ask('fetch', { url: new URL(url, location.href).href, method: init.method || 'GET', headers: { ...init.headers }, body: init.body || undefined }); } catch (e) { console.info('[Reflashed] ' + url + ': ' + e.message); throw err; }
      const empty = /^(HEAD)$/i.test(init.method || '') || [101, 204, 205, 304].includes(r.status), res = new Response(empty ? null : r.body, { status: r.status, headers: [...r.headers].filter(([k]) => !/^content-encoding|^content-length/i.test(k)) });
      Object.defineProperty(res, 'url', { value: r.url }); return res;
    },
  };
  host.ready = ask('settings').then((o) => { Object.assign(host.user, o); mapRuffle(); });

  // ---- window.Reflashed: a page's own configuration joins ours instead of replacing it
  const FW = { host, config: { favorFlash: false } };
  Object.defineProperty(window, 'Reflashed', { configurable: false, enumerable: true, get: () => FW, set: (v) => { if (v && v !== FW && v.config) Object.assign(FW.config, v.config); } });

  // ---- window.RufflePlayer
  const NAMES = { parameters: 'flashVars', backgroundColor: 'bgcolor', openUrlMode: 'openUrl', urlRewriteRules: 'urlRewrites', allowFullscreen: 'allowFullScreen' };
  const options = (c) => {   // Ruffle's options by our names
    const o = {};
    for (const [k, v] of Object.entries(c || {})) {
      if (v === undefined || v === null || ['url', 'data', 'swfFileName', 'publicPath', 'polyfills', 'favorFlash', 'jit'].includes(k)) continue;
      if (k === 'allowScriptAccess' && typeof v === 'boolean') o[k] = v ? 'always' : 'never'; else if (k === 'contextMenu') o[k] = !(v === false || v === 'off');
      else if (k === 'splashScreen') o.showLoading = v; else o[NAMES[k] || k] = v;
    }
    return o;
  };
  let config = {};
  const mapRuffle = () => { Object.assign(FW.config, options(config)); if (config.polyfills === false) FW.config.polyfills = false; };
  // the elements answer as Ruffle's do: ruffle() and its older form, the same methods on the element itself
  const ready = (p) => Math.max(0, Math.min(2, p.readyState));
  const load = async (p, what) => {   // done once the movie is on its way, not when it plays: that may take a click
    const q = typeof what === 'string' ? { url: what } : what || {}; if (!('url' in q) && !('data' in q)) throw new Error('Argument 0 must contain a `url` or `data` key');
    const own = p.config || {}, c = { ...options(config), ...options(own), ...options(q) }; p._loaded = { ...config, ...own, ...q }; p._last = q; delete p._given;
    const go = p._reload(q.data ? { bytes: q.data instanceof Uint8Array ? q.data : new Uint8Array(q.data), name: q.swfFileName || 'movie.swf' } : q.url, { config: c });
    await new Promise((ok) => { const on = () => { if (p.state !== 'idle') { p.removeEventListener('reflashed-state', on); ok(); } }; p.addEventListener('reflashed-state', on); go.then(ok, ok); });
  };
  const message = (p, text) => { const d = D.createElement('div'), t = D.createElement('p'), b = D.createElement('button'); t.textContent = text; b.textContent = 'Continue'; b.onclick = () => d.remove();
    d.style.cssText = 'position:absolute;inset:0;z-index:5;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:8px;padding:8px;box-sizing:border-box;overflow:auto;background:#0b1f14;color:#fff;font:14px sans-serif;text-align:center;white-space:pre-wrap'; d.append(t, b); p.shadowRoot.append(d); };
  const save = async (p) => { const b = p._bytes || await (await host.fetch(p.swfUrl)).arrayBuffer(), a = D.createElement('a'); a.href = URL.createObjectURL(new Blob([b], { type: 'application/x-shockwave-flash' })); a.download = p._name || 'movie.swf'; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 1e4); };
  const full = () => D.fullscreenElement || D.webkitFullscreenElement;
  const METHODS = {
    setFullscreen(on) { if (on) this.enterFullscreen(); else this.exitFullscreen(); }, enterFullscreen() { (this.requestFullscreen || this.webkitRequestFullscreen).call(this); }, exitFullscreen() { if (full() === this) (D.exitFullscreen || D.webkitExitFullscreen).call(D); },
    displayMessage(t) { message(this, t); }, downloadSwf() { return save(this); }, addFSCommandHandler(f) { (this._fs || (this._fs = [])).push(f); }, play() { return this.state === 'running' ? (this.resume(), Promise.resolve(this)) : PLAY.call(this); },
    callExternalInterface(n, ...a) { try { return this.callExternal(n, ...a); } catch (e) { if (this.instance && typeof this[n] === 'function') throw e; } },
    reload() { if (!this._last && !this.swfUrl) return Promise.reject(new Error("Cannot reload if load wasn't first called")); return load(this, this._last || this.swfUrl); },
  };
  const READ = { fullscreenEnabled: () => !!(D.fullscreenEnabled || D.webkitFullscreenEnabled), isFullscreen: (p) => full() === p, loadedConfig: (p) => p._loaded || null, suspended: (p) => !p.isPlaying };
  const trace = { set(f) { if (!this._tracer) this.addEventListener('reflashed-trace', (e) => { if (typeof this._tracer === 'function') this._tracer(e.detail); }); this._tracer = f; }, get() { return this._tracer; }, configurable: true };
  let PLAY;
  host.define = (Player) => {
    PLAY = Player.prototype.play; const d = { traceObserver: trace, ruffle: { value(v = 1) { if (v !== 1) throw new Error(`Version ${v} not supported.`); return this._api || (this._api = api(this)); }, configurable: true, writable: true } };
    for (const [k, f] of Object.entries(METHODS)) d[k] = { value: f, configurable: true, writable: true };
    for (const [k, f] of Object.entries(READ)) d[k] = { get() { return f(this); }, configurable: true };
    Object.defineProperties(Player.prototype, d);
  };
  const api = (p) => {
    const a = { load: (w) => load(p, w), resume() { if (p.state === 'ready') p.play().catch(() => {}); else p.resume(); }, suspend: () => p.pause(), requestFullscreen: () => p.enterFullscreen() };
    for (const k of ['reload', 'setFullscreen', 'exitFullscreen', 'downloadSwf', 'displayMessage', 'addFSCommandHandler', 'callExternalInterface']) a[k] = (...x) => p[k](...x);
    for (const k of ['volume', 'metadata', 'config', 'isPlaying', 'traceObserver', ...Object.keys(READ)]) Object.defineProperty(a, k, { get: () => p[k], set: (v) => { p[k] = v; }, enumerable: true });
    Object.defineProperty(a, 'readyState', { get: () => ready(p), enumerable: true }); return a;
  };
  // the names of Ruffle's elements, which pages style and look for: always for a player a script made, and for the page's movies where the page knows Ruffle
  const tags = {}; let used = false;
  const tag = (n) => { if (tags[n]) return tags[n]; if (customElements.get(n)) return FW.TAG; const node = { 'ruffle-embed': 'EMBED', 'ruffle-object': 'OBJECT' }[n];
    customElements.define(n, class extends customElements.get(FW.TAG) { get nodeName() { return node || super.nodeName; }
      // written in the page itself: Ruffle plays it as soon as the tag is known
      connectedCallback() { super.connectedCallback(); if (node) setTimeout(() => { const u = this.getAttribute('src') || this.getAttribute('data'); if (!u || !this.isConnected || this._given || this.state !== 'idle') return;
        const q = {}; for (const k of ['flashvars', 'base', 'scale', 'salign', 'wmode', 'quality', 'bgcolor', 'allowscriptaccess', 'menu']) if (this.hasAttribute(k)) q[k] = this.getAttribute(k); this.params = q;
        this.load(new URL(u, D.baseURI).href, { swfBase: q.base ? new URL(q.base, D.baseURI).href : undefined }).catch((e) => console.info('[Reflashed] ' + e.message)); }, 0); } }); return (tags[n] = n); };
  host.tag = (n) => { if (D.querySelector('script[src*="ruffle" i]')) used = true; if (used) mapRuffle(); return used ? tag('ruffle-' + n) : FW.TAG; };
  const create = () => {
    FW.createPlayer(); const p = D.createElement(tag('ruffle-player')); p.load = (what) => load(p, what); return p;
  };
  // the version's date is today's: sites that prefer a new enough extension to their own copy then do not load that at all
  const source = { version: '1.0.0+' + new Date().toISOString().slice(0, 10), polyfill() {}, pluginPolyfill() {}, createPlayer: create, options: {} }, pick = () => source;
  const sources = { extension: source }; Object.defineProperty(sources, 'local', { get: () => source, set() {}, enumerable: false });
  // a copy of Ruffle that loads now takes "invoked" and "polyfills" over and leaves the page's movies alone; one that is here already is told so
  const shadow = { version: '0.1.0', invoked: true, newestName: 'extension', sources, newest: pick, satisfying: pick, localCompatible: pick, local: pick, newestSourceName: () => 'extension', init() {}, superseded() {},
    get config() { return config; }, set config(v) { used = true; config = v || {}; mapRuffle(); } };
  const quiet = (r) => { used = true; if (!r || r === shadow) return; if (r.config && r.config !== config) { config = { ...r.config, ...config }; mapRuffle(); try { r.config = { ...r.config, polyfills: false }; } catch (e) { /* frozen */ } } try { r.invoked = true; } catch (e) { /* frozen */ } };
  if (window.RufflePlayer) quiet(window.RufflePlayer);
  try { Object.defineProperty(window, 'RufflePlayer', { configurable: false, enumerable: true, get: () => shadow, set: quiet }); } catch (e) { /* Ruffle's extension got here first; it is quiet now */ }
})();
