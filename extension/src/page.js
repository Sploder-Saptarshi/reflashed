// The page's own world, before any of its scripts: gives the player (reflashed.js, next in the manifest's order) its glue, and stands in for
// Ruffle, whether the site brings its own copy or the visitor also has Ruffle's extension.
(() => {
  const D = document, on = D.addEventListener.bind(D), off = D.removeEventListener.bind(D), send = D.dispatchEvent.bind(D), CE = CustomEvent, nativeFetch = window.fetch.bind(window);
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
    // as the page first (its cookies, its CORS rights), then without cookies, then the extension, by Flash's own rules (policy.js)
    fetch: async (url, init = {}) => {
      const get = !init.method || /^(GET|HEAD)$/i.test(init.method); let err;
      try { return await nativeFetch(url, init); } catch (e) { err = e; }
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
  const create = () => {
    const p = FW.createPlayer(), load = p.load.bind(p); let own = {};
    p.load = (what) => {
      const q = typeof what === 'string' ? { url: what } : what || {}, c = { ...options(config), ...options(own), ...options(q) };
      return load(q.data ? { bytes: q.data instanceof Uint8Array ? q.data : new Uint8Array(q.data), name: q.swfFileName || 'movie.swf' } : q.url, { config: c });
    };
    Object.defineProperty(p, 'config', { get: () => p._cfg || own, set: (v) => { if (p.state === 'idle') own = v || {}; p._cfg = v; }, configurable: true }); p._cfg = {};
    const api = { load: p.load, resume: () => p.resume(), suspend: () => p.pause(), requestFullscreen: () => p.requestFullscreen(), exitFullscreen: () => D.exitFullscreen(), callExternalInterface: (n, ...a) => p.callExternal(n, ...a), reload: async () => {} };
    for (const k of ['volume', 'readyState', 'metadata', 'config']) Object.defineProperty(api, k, { get: () => p[k], set: (v) => { p[k] = v; } });
    Object.defineProperty(api, 'suspended', { get: () => !p.isPlaying }); Object.defineProperty(api, 'loadedConfig', { get: () => own });
    p.ruffle = () => api; return p;
  };
  const source = { version: '1.0.0', polyfill() {}, pluginPolyfill() {}, createPlayer: create }, pick = () => source;
  // a copy of Ruffle that loads now takes "invoked" and "polyfills" over and leaves the page's movies alone; one that is here already is told so
  const shadow = { version: '0.1.0', invoked: true, newestName: 'reflashed', sources: { reflashed: source }, newest: pick, satisfying: pick, localCompatible: pick, local: pick, newestSourceName: () => 'reflashed', init() {}, superseded() {},
    get config() { return config; }, set config(v) { config = v || {}; mapRuffle(); } };
  const quiet = (r) => { if (!r || r === shadow) return; if (r.config && r.config !== config) { config = { ...r.config, ...config }; mapRuffle(); try { r.config = { ...r.config, polyfills: false }; } catch (e) { /* frozen */ } } try { r.invoked = true; } catch (e) { /* frozen */ } };
  quiet(window.RufflePlayer);
  try { Object.defineProperty(window, 'RufflePlayer', { configurable: false, enumerable: true, get: () => shadow, set: quiet }); } catch (e) { /* Ruffle's extension got here first; it is quiet now */ }
})();
