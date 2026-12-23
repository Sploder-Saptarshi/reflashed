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
    const f = D.createElement('iframe'), set = {}; for (const k of ['autoplay', 'volume', 'quality', 'baseUrl', 'storage', 'socketProxy', 'openUrl', 'contextMenu', 'forceScale', 'forceAlign', 'letterbox', 'frameRate', 'playerVersion', 'scriptSeconds', 'wheel', 'gamepad', 'showLoading']) { const v = el.option(k); if (v !== undefined && v !== null && typeof v !== 'function') set[k] = v; }
    f.allow = 'autoplay; fullscreen; camera; microphone'; f.style.cssText = 'position:absolute;inset:0;width:100%;height:100%;border:0';
    f.src = await ask('page', { hash: JSON.stringify({ url, params: el.params, set: { baseUrl: D.baseURI, ...set } }) });
    el._overlay(null); if (el.option('showLoading') === false) { el._clear = true; el._ownSize(); } el.shadowRoot.querySelector('.stage').append(f); await new Promise((ok) => { f.onload = ok; }); el._set('running', url); return true;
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
  let used = false;
  const NAMES = { parameters: 'flashVars', backgroundColor: 'bgcolor', allowFullscreen: 'allowFullScreen', gamepadButtonMapping: 'gamepad' }, low = (v) => (typeof v === 'string' ? v.toLowerCase() : v);
  const options = (c) => {   // Ruffle's options by our names
    const o = {};
    for (const [k, v] of Object.entries(c || {})) {
      if (v === undefined || v === null || ['url', 'data', 'swfFileName', 'publicPath', 'polyfills', 'favorFlash', 'jit', 'fontSources', 'defaultFonts'].includes(k)) continue;
      if (k === 'allowScriptAccess' && typeof v === 'boolean') o[k] = v ? 'always' : 'never'; else if (k === 'contextMenu') o[k] = !(v === false || low(v) === 'off');
      else if (k === 'splashScreen' || k === 'preloader') o.showLoading = o.showLoading !== false && v !== false; else if (k === 'openUrlMode') o.openUrl = low(v); else if (k === 'letterbox' || k === 'autoplay') o[k] = low(v);
      // a text is a whole address here, and "$" nothing special in what replaces it
      else if (k === 'urlRewriteRules') o.urlRewrites = [...v].map(([a, b]) => (typeof a === 'string' ? [new RegExp('^' + a.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '$'), String(b).replace(/\$/g, '$$$$')] : [a, b]));
      else if (k === 'maxExecutionDuration') { const s = +(typeof v === 'object' ? v.secs : v); if (s > 0 && s !== 15) o.scriptSeconds = s; } else if (k === 'scrollingBehavior') o.wheel = low(v) === 'always' ? 'page' : ''; else o[NAMES[k] || k] = v;
    }
    return o;
  };
  // what a movie gets that sets nothing (loadedConfig shows it)
  const DEFAULTS = { allowScriptAccess: false, parameters: {}, autoplay: 'auto', backgroundColor: null, letterbox: 'fullscreen', unmuteOverlay: 'visible', upgradeToHttps: true, compatibilityRules: true, favorFlash: true, warnOnUnsupportedContent: true, logLevel: 'error', showSwfDownload: false, contextMenu: 'on', preloader: true, splashScreen: true, maxExecutionDuration: 15, base: null, menu: true, allowFullscreen: false, salign: '', fullScreenAspectRatio: '', forceAlign: false, quality: null, scale: 'showAll', forceScale: false, frameRate: null, wmode: 'window', publicPath: null, polyfills: true, playerVersion: null, preferredRenderer: null, openUrlMode: 'allow', allowNetworking: 'all', openInNewTab: null, socketProxy: [], fontSources: [], defaultFonts: {}, credentialAllowList: [], playerRuntime: 'flashPlayer', gamepadButtonMapping: {}, urlRewriteRules: [], scrollingBehavior: 'smart', deviceFontRenderer: 'embedded', backgroundExecutionMode: 'mainThread' };
  // fontSources: TrueType files, known by the names in them; defaultFonts says which stand for _sans, _serif and _typewriter
  const fontFiles = new Map();
  const fontNames = (b) => { const d = new DataView(b), names = new Set(); if (![0x10000, 0x74727565].includes(d.getUint32(0))) return [];
    for (let i = d.getUint16(4); i--;) { const e = 12 + i * 16; if (d.getUint32(e) !== 0x6e616d65) continue; const t = d.getUint32(e + 8), s = t + d.getUint16(t + 4);
      for (let k = d.getUint16(t + 2); k--;) { const r = t + 6 + k * 12, wide = d.getUint16(r) !== 1; if (![1, 4, 6].includes(d.getUint16(r + 6))) continue; let x = ''; for (let o = s + d.getUint16(r + 10), end = o + d.getUint16(r + 8); o < end; o += wide ? 2 : 1) x += String.fromCharCode(wide ? d.getUint16(o) : d.getUint8(o)); names.add(x); } }
    return [...names]; };
  const fonts = async (c) => { const map = {};
    for (const u of c.fontSources || []) { const a = new URL(u, D.baseURI).href; if (!fontFiles.has(a)) fontFiles.set(a, (async () => { try { const b = await (await host.fetch(a)).arrayBuffer(), url = URL.createObjectURL(new Blob([b])); return fontNames(b).map((n) => [n, url]); } catch (e) { console.info('[Reflashed] font ' + a + ': ' + e.message); return []; } })()); Object.assign(map, Object.fromEntries(await fontFiles.get(a))); }
    const find = (n) => { for (const k in map) if (low(k) === low(n)) return map[k]; };
    for (const [k, n] of [['sans', '_sans'], ['serif', '_serif'], ['typewriter', '_typewriter']]) for (const f of (c.defaultFonts || {})[k] || []) { const u = find(f); if (u) { map[n] = u; break; } }
    return Object.keys(map).length ? map : null; };
  let config = {};
  const mapRuffle = () => { Object.assign(FW.config, options(config)); if (config.polyfills === false) FW.config.polyfills = false; };
  // the elements answer as Ruffle's do: ruffle() and its older form, the same methods on the element itself
  const ready = (p) => Math.max(0, Math.min(2, p.readyState));
  const load = async (p, what) => {   // done once the movie is on its way, not when it plays: that may take a click
    const q = typeof what === 'string' ? { url: what } : what || {}; if (!('url' in q) && !('data' in q)) throw new Error('Argument 0 must contain a `url` or `data` key');
    const own = p.config || {}, c = { ...options(config), ...options(own), ...options(q) }; const all = p._loaded = { ...DEFAULTS, ...config, ...own, ...q }; p._last = q; delete p._given; used = true;
    const f = await fonts(all); if (f) c.fonts = { ...f, ...c.fonts };
    const go = p._reload(q.data ? { bytes: q.data instanceof Uint8Array ? q.data : new Uint8Array(q.data), name: q.swfFileName || 'movie.swf' } : q.url, { config: c });
    if (typeof all.openInNewTab === 'function' && q.url) { const on = () => { if (p.state === 'idle' || p.state === 'loading') return; p.removeEventListener('reflashed-state', on);
      if (p.state === 'error') message(p, "This movie can't play here.", 'Open in a new tab', () => { const u = new URL(q.url, D.baseURI); for (const [k, v] of new URLSearchParams(all.parameters || '')) u.searchParams.set(k, v); all.openInNewTab(u); }); }; p.addEventListener('reflashed-state', on); }
    await new Promise((ok) => { const on = () => { if (p.state !== 'idle') { p.removeEventListener('reflashed-state', on); ok(); } }; p.addEventListener('reflashed-state', on); go.then(ok, ok); });
  };
  const message = (p, text, button = 'Continue', then) => { const d = D.createElement('div'), t = D.createElement('p'), b = D.createElement('button'); t.textContent = text; b.textContent = button; b.onclick = () => { if (then) then(); else d.remove(); };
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
  const tags = {};
  // keys that a script makes (a page's own touch controls, a pad): Ruffle hears them anywhere in the page, when it has the focus
  const CODES = { Backspace: 8, Tab: 9, Enter: 13, Shift: 16, Control: 17, Alt: 18, CapsLock: 20, Escape: 27, ' ': 32, Space: 32, PageUp: 33, PageDown: 34, End: 35, Home: 36, ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, Insert: 45, Delete: 46 };
  const codeOf = (e) => { const c = e.code || '', k = e.key || ''; return e.keyCode || CODES[c] || CODES[c.replace(/(Left|Right)$/, '')] || (/^Key[A-Z]$/.test(c) ? c.charCodeAt(3) : /^Digit\d$/.test(c) ? c.charCodeAt(5) : /^Numpad\d$/.test(c) ? 96 + +c[6] : CODES[k] || (/^[a-z0-9]$/i.test(k) ? k.toUpperCase().charCodeAt(0) : 0)); };
  let last = null; const mine = (e) => e.composedPath().find((n) => n && n._reload && n.ruffle);
  for (const t of ['pointerdown', 'focusin']) on(t, (e) => { last = mine(e) || (t === 'pointerdown' || e.isTrusted ? null : last); }, true);
  const nativeListen = window.addEventListener.bind(window);
  for (const t of ['keydown', 'keyup']) nativeListen(t, (e) => {
    if (e.isTrusted || !used || e.composedPath().some((n) => n && n.localName === 'canvas' && n.getRootNode().host)) return;
    const all = (FW.players || []).filter((p) => p.isConnected && p.instance), p = mine(e) || (last && last.isConnected ? last : all.length === 1 ? all[0] : null), i = p && p.instance; if (i && i.player && i.player.press) i.player.press(t === 'keydown', e.key && e.key !== 'Unidentified' ? e.key : '', codeOf(e));
  });
  // a hidden page's movies stop where the page asks for it; full screen turns a phone as the page says
  on('visibilitychange', () => { for (const p of FW.players || []) if (p._loaded && p._loaded.backgroundExecutionMode === 'none') { if (D.hidden) { if ((p._hid = p.isPlaying)) p.pause(); } else if (p._hid) { p._hid = false; p.resume(); } } });
  for (const t of ['fullscreenchange', 'webkitfullscreenchange']) on(t, () => { const p = full(), a = p && p._loaded && low(p._loaded.fullScreenAspectRatio), o = screen.orientation; try { if (['portrait', 'landscape', 'any'].includes(a)) o.lock(a).catch(() => {}); else if (!p && o && o.unlock && used) o.unlock(); } catch (e) { /* no such thing here */ } });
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
