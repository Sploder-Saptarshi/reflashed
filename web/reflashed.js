// reflashed.js - drop-in polyfill: Flash content on WebAssembly (Adobe AIR 32's runtime retargeted to wasm), like Ruffle's web polyfill. One tag:  <script src="https://host/reflashed.js"></script>
// It finds <object>/<embed> Flash content (also added later), replaces each with a <reflashed-player> element and plays the SWF. It does nothing when real Flash is installed.
// Configuration: window.Reflashed = { config: { ... } } before the script tag, for the whole page; element.config = { ... } or load(url, { config }) for one
// player; or attributes on <reflashed-player> (socketProxy is socket-proxy). All options with their defaults are in DEFAULTS below, described in docs/API.md.
// The engine is the AIR 32 runtime build (assets/air_player.wasm, gles2_sigs.json, gl_extra.json, fonts/; js/air/*.js). It needs WebGL2 and wasm SIMD/exceptions (air_player_nt.wasm where wasm tail calls are missing), not JSPI or threads. ?jit=0 or config.jit=false: AS3 in the interpreter only.
// Assets are located relative to this script (document.currentScript) or config.publicPath:  <publicPath>js/*.js  <publicPath>assets/*[.br]. See docs/HOWTO.md. (The Flash Player 32 engine was removed in Session 70: commit 008201f.)
(function () {
  'use strict';
  if (window.Reflashed && window.Reflashed.__loaded) return;
  const RF = window.Reflashed = window.Reflashed || {};
  const MIME = 'application/x-shockwave-flash', CLSID = 'clsid:d27cdb6e-ae6d-11cf-96b8-444553540000', TAG = 'reflashed-player', VW = 320, VH = 240;   // VW x VH: placeholder box until the SWF header is read (then: SWF size, or the embed's width/height)
  const host = RF.host || null; delete RF.host;   // the browser extension's glue (extension/src/page.js): it fetches the player's files and compiles for pages that would not let us
  const DEFAULTS = { polyfills: true, favorFlash: true, autoplay: 'auto', publicPath: null, spoofPlugin: true, jit: null, hwVideo: true, verbose: false, trace: false, preloadRuntime: true,
    // what the movie may do: its site's SharedObjects ('ask' as Flash Player over 100 KB, 'allow', 'deny' or a number of bytes; kept in store: 'local', 'session' or 'none'), camera and
    // microphone ('ask', 'allow', 'deny'), links ('allow', 'confirm', 'deny' or a function), TCP and RTMP (a WebSocket proxy: tools/socketproxy.js), Workers
    storage: 'ask', store: 'local', camera: 'ask', openUrl: 'allow', socketProxy: null, workers: true,
    urlRewrites: null, upgradeToHttps: true, fonts: null, contextMenu: true, globalSettings: null, volume: 1, showLoading: true, baseUrl: null, scriptStuck: 'ask',
    // the HTML parameters, for movies whose markup does not give them: flashVars, scale, salign, bgcolor, menu, wmode, quality, base, play, loop, allowScriptAccess, ...
  };
  const kebab = (k) => k.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase());
  const value = (s) => (s === '' || s === 'true' ? true : s === 'false' ? false : /^\d+(\.\d+)?$/.test(s) ? +s : /^\s*[[{]/.test(s) ? JSON.parse(s) : s);
  RF.config = Object.assign({}, DEFAULTS, RF.config || {});
  RF.__loaded = true; RF.version = '0.1.0'; RF.players = []; RF.TAG = TAG;
  const cfg = () => RF.config;
  // what the visitor chose: in the extension's settings, or on this site in the player's Global Settings window (airsettings.js)
  let mine = {}; if (!host) try { mine = JSON.parse(localStorage.getItem('reflashed.settings:' + location.origin) || '{}').opts || {}; } catch (e) { /* no storage */ }
  const user = () => (host ? host.user : mine);
  const scriptUrl = (document.currentScript && document.currentScript.src) || (() => { const s = [...document.scripts].reverse().find((x) => /reflashed[^/]*\.js(\?|$)/.test(x.src)); return s ? s.src : location.href; })();
  const root = () => new URL(cfg().publicPath ? String(cfg().publicPath).replace(/\/?$/, '/') : '.', cfg().publicPath ? location.href : scriptUrl).href;
  const JS = (n) => root() + 'js/' + n, AS = (n) => root() + 'assets/' + n;

  // ---- real Flash detection (as Ruffle): navigator.plugins['Shockwave Flash'] / mimeTypes[...].enabledPlugin that is not our own spoof
  const realFlash = () => { try { const p = navigator.plugins && navigator.plugins['Shockwave Flash'], m = navigator.mimeTypes && navigator.mimeTypes[MIME];
    return !!((p && !p.__reflashed && p.filename !== 'ruffle.js') || (m && m.enabledPlugin && !m.enabledPlugin.__reflashed && m.enabledPlugin.filename !== 'ruffle.js')); } catch (_) { return false; } };
  const hadFlash = realFlash();
  RF.deactivated = hadFlash && cfg().favorFlash !== false ? 'Flash Player is installed' : (cfg().polyfills === false ? 'config.polyfills=false' : null);
  // Make plugin sniffing scripts (swfobject) believe Flash 32 exists, so they embed instead of showing "get Flash" text.
  function spoofPlugin() { try {
    const mt = { type: MIME, suffixes: 'swf', description: 'Shockwave Flash' }, pl = { name: 'Shockwave Flash', description: 'Shockwave Flash 32.0 r0', filename: 'reflashed.js', length: 1, 0: mt, __reflashed: true, item: (i) => (i === 0 ? mt : null), namedItem: (n) => (n === MIME ? mt : null) }; mt.enabledPlugin = pl;
    const wrap = (real, key, ours, name) => new Proxy(real, { get(t, k) { if (k === name || k === String(t.length)) return ours; if (k === 'length') return t.length + 1; if (k === 'namedItem') return (n) => (n === name ? ours : t.namedItem(n)); if (k === 'item') return (i) => (i === t.length ? ours : t.item(i)); const v = Reflect.get(t, k, t); return typeof v === 'function' ? v.bind(t) : v; } });
    Object.defineProperty(navigator, 'plugins', { configurable: true, get: () => wrap(Object.getPrototypeOf(navigator).__lookupGetter__('plugins').call(navigator), 'plugins', pl, 'Shockwave Flash') });
    Object.defineProperty(navigator, 'mimeTypes', { configurable: true, get: () => wrap(Object.getPrototypeOf(navigator).__lookupGetter__('mimeTypes').call(navigator), 'mimeTypes', mt, MIME) }); } catch (_) {} }

  // ---- runtime loading (memoised per backend)
  const loaded = {};
  const once = (k, f) => loaded[k] || (loaded[k] = f().catch((e) => { delete loaded[k]; throw e; }));
  const script = (u) => once('s:' + u, () => new Promise((ok, no) => { const e = document.createElement('script'); e.src = u; e.onload = ok; e.onerror = () => no(new Error('cannot load ' + u)); document.head.appendChild(e); }));
  const css = (u) => once('c:' + u, () => new Promise((ok) => { const l = document.createElement('link'); l.rel = 'stylesheet'; l.href = u; l.onload = l.onerror = ok; document.head.appendChild(l); }));
  function runtime() { return once('rt', async () => { if (host) return host.scripts(); css(JS('vendor/7css/7.scoped.css')); await script(JS('ctxmenu.js'));
    for (const n of ['swfsize.js', 'gles2.js', 'air/airgl.js', 'air/airglyphs.js', 'air/airsettings.js', 'air/aircapture.js', 'air/airhost.js', 'air/airplayer.js']) await script(JS(n)); }); }
  const sizeLib = () => (host ? runtime() : script(JS('swfsize.js')));   // SwfSize.parse(bytes): FrameSize from the SWF header
  // the compiled module and the GL signature tables, shared by every player on the page
  // two builds: air_player.wasm uses wasm tail calls (Chrome 112+, Firefox 121+, Safari 18.2+); air_player_nt.wasm has
  // none (Firefox 115-120, Safari 16.4-18.1; about 6-10% slower). A one-function module with return_call tells them apart.
  const tailCalls = () => { try { return WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 6, 1, 4, 0, 18, 0, 11])); } catch (e) { return false; } };
  const airWasmName = () => (tailCalls() ? 'air_player.wasm' : 'air_player_nt.wasm');
  const airModule = () => once('airwasm', async () => { const n = airWasmName(); if (host) return host.module(n); const r = await fetch(AS(n)); if (!r.ok) throw new Error(n + ': HTTP ' + r.status);
    return WebAssembly.compileStreaming ? WebAssembly.compileStreaming(r).catch(async () => WebAssembly.compile(await (await fetch(AS(n))).arrayBuffer())) : WebAssembly.compile(await r.arrayBuffer()); });
  const airSigs = () => once('airsigs', async () => { const [a, b] = await Promise.all(host ? ['gles2_sigs.json', 'gl_extra.json'].map((n) => host.asset(n).then((t) => JSON.parse(new TextDecoder().decode(t)))) : [fetch(AS('gles2_sigs.json')).then((r) => r.json()), fetch(AS('gl_extra.json')).then((r) => r.json())]); return { ...a, ...b }; });
  let chain = Promise.resolve();   // players start one after another (each instance needs ~hundreds of MB while starting)
  const serial = (f) => { const p = chain.then(f); chain = p.catch(() => {}); return p; };
  // a movie no visitor can click (tiny, outside the page, transparent) is there for the page's scripts: it starts at once, as in Flash; its sound still waits for a gesture
  const unclickable = (el) => {
    const r = el.getBoundingClientRect(); if (!el.getClientRects().length) return false; if (r.width < 16 || r.height < 16 || r.right + scrollX <= 0 || r.bottom + scrollY <= 0) return true;
    const c = getComputedStyle(el); if (c.pointerEvents === 'none' || c.visibility === 'hidden') return true;
    for (let e = el; e; e = e.parentElement || (e.getRootNode() || {}).host) if (getComputedStyle(e).opacity === '0') return true; return false;
  };
  const canAutoplay = () => { try { if (navigator.userActivation && navigator.userActivation.hasBeenActive) return true; if (navigator.getAutoplayPolicy) return navigator.getAutoplayPolicy('audiocontext') === 'allowed'; const c = new (window.AudioContext || window.webkitAudioContext)(), ok = c.state === 'running'; c.close(); return ok; } catch (_) { return true; } };

  // ---- the player element
  const CSS = ':host{display:inline-block;position:relative;overflow:hidden;background:#000;vertical-align:top;line-height:0;max-width:100%}:host([hidden]){display:none}.stage{position:absolute;inset:0;display:flex;align-items:center;justify-content:center}canvas,.ov{-webkit-user-select:none;user-select:none}.err{-webkit-user-select:text;user-select:text;cursor:text}canvas{display:block;outline:none;width:100%;height:100%}' +
    '.ov{direction:ltr;letter-spacing:normal;word-spacing:normal;text-transform:none;text-indent:0;text-shadow:none;white-space:normal;position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;font:14px/1.3 sans-serif;color:#fff;background:rgba(0,0,0,.65);text-align:center;padding:8px;box-sizing:border-box;overflow:auto;cursor:default}.ov[hidden]{display:none}' +
    '.play{width:72px;height:72px;border-radius:50%;border:0;background:#2a7de1;cursor:pointer;position:relative}.play:after{content:"";position:absolute;left:28px;top:20px;border-style:solid;border-width:16px 0 16px 26px;border-color:transparent transparent transparent #fff}' +
    '.bar{width:60%;max-width:240px;height:6px;background:#444;margin-top:10px;border-radius:3px;overflow:hidden}.bar i{display:block;height:100%;width:0;background:#4aa3ff}.err{color:#ffb4b4;max-width:90%;word-break:break-word}';
  function define() {
    if (customElements.get(TAG)) return;
    class ReflashedPlayer extends HTMLElement {
      constructor() {
        super(); this.state = 'idle'; this._lastView = null; this.instance = null; this.swfUrl = null; this.params = {}; this.config = {}; this.onLog = null;
        // Hooks for the ExternalInterface / LocalConnection / JS-API work (not implemented yet): callbacks registered by the guest or the page hang off this object; `instance` is the running backend object.
        this._vol = null; this._paused = false;
        const sr = this.attachShadow({ mode: 'open' }); sr.innerHTML = '<div class="stage"><canvas width="' + VW + '" height="' + VH + '" tabindex="0"></canvas></div><div class="ov" hidden></div>';
        try { const sh = new CSSStyleSheet(); sh.replaceSync(CSS); sr.adoptedStyleSheets = [sh]; } catch (_) { const st = document.createElement('style'); st.textContent = CSS; sr.prepend(st); }   // a style sheet object: a Content-Security-Policy may forbid <style>
        this.canvas = sr.querySelector('canvas'); this.ov = sr.querySelector('.ov'); this._ro = new ResizeObserver(() => this._fit()); this._ro.observe(this);
      }
      connectedCallback() { if (!this._init) { this._init = true; RF.players.push(this);
          // no explicit size (attribute / inline style / CSS) -> the element takes the SWF's size once the header is read (like the standalone projector); until then a 320x240 placeholder
          this._autoW = !this.style.width && !this.hasAttribute('width') && !this.clientWidth; this._autoH = !this.style.height && !this.hasAttribute('height') && !this.clientHeight;
          if (this._autoW) this.style.width = VW + 'px'; if (this._autoH) this.style.height = VH + 'px'; }
        this._onWin = this._onWin || (() => this._fit()); addEventListener('resize', this._onWin);   // browser zoom / moving to another screen change devicePixelRatio and fire window resize
        this._fit(); }
      disconnectedCallback() { if (this._onWin) removeEventListener('resize', this._onWin); /* element may be moved; destroy() is explicit */ }
      // SWF size known (header): auto-sized axes follow the SWF; a lone auto height keeps the SWF aspect under the given width
      _setSwfSize(sz) { this.swfSize = sz; if (!sz) return; this.dispatchEvent(new CustomEvent('loadedmetadata', { detail: sz })); if (this._autoW) { this.style.width = sz.w + 'px'; this._autoW = false; this._swfW = true; } if (this._autoH) { this.style.height = this._swfW ? sz.h + 'px' : ''; if (!this._swfW) this._ratioH = true; this._autoH = false; } this._fit(); }
      // current view in CSS px + device scale: the canvas fills the element; Flash does the scaling (scale/salign params) inside the view
      _view() { const w = this.clientWidth; let h = this.clientHeight; if (!w) return null; const r = this.swfSize ? this.swfSize.h / this.swfSize.w : VH / VW;
        if (h < 8 || this._ratioH) { h = Math.max(1, Math.round(w * r)); if (this.style.height !== h + 'px') this.style.height = h + 'px'; }   // height:% inside an auto-height parent, or no height given with a width
        // Session 54: no letterbox workaround. Flash itself starts with stage.align "" (centred, like native); the "TL" seen in Haxe test SWFs came from flash.Boot (it sets align = "TOP_LEFT" when empty).
        if (this.canvas) { this.canvas.style.width = ''; this.canvas.style.height = ''; }
        return { w, h, dpr: window.devicePixelRatio || 1 }; }
      _fit() { const v = this._view(); if (!v) return; const i = this.instance, o = this._lastView; if (o && o.w === v.w && o.h === v.h && o.dpr === v.dpr) return; this._lastView = v; if (i && i.player) i.player.resize(); this.dispatchEvent(new CustomEvent('reflashed-resize', { detail: v })); }
      // ---- JavaScript API (Session 49). Events: reflashed-state (detail.state), 'loadedmetadata' (SWF header read: .metadata), 'ready' (player running), 'reflashed-callback' (AS3 addCallback seen, detail.name), 'reflashed-resize'.
      // ExternalInterface callbacks registered by the SWF appear as methods of this element (el.myCallback(args) -> return value); callExternal(name, ...args) calls any of them by name.
      get readyState() { return { idle: 0, loading: 1, ready: 2, starting: 3, running: 4, error: -1 }[this.state] ?? 0; }   // 0 idle, 1 loading, 2 loaded (waiting for click), 3 starting, 4 running, -1 error
      get metadata() { return this.swfSize || null; }
      get isPlaying() { return this.state === 'running' && !this._paused; }
      get volume() { return this._vol === null ? +this.option('volume') : this._vol; } set volume(v) { v = Math.max(0, Math.min(1, +v)); if (v !== v) return; this._vol = v; const i = this.instance; if (i && i.player && i.player.setVolume) i.player.setVolume(v); this.dispatchEvent(new CustomEvent('volumechange')); }
      pause() { this._paused = true; const i = this.instance; if (i && i.player) i.player.pause(); this.dispatchEvent(new CustomEvent('pause')); }
      resume() { this._paused = false; const i = this.instance; if (i && i.player) i.player.resume(); this.dispatchEvent(new CustomEvent('playing')); }
      callExternal(name, ...args) { if (!this.instance) throw new Error('player not running'); if (typeof this[name] !== 'function') throw new Error('no ExternalInterface callback ' + name); return this[name](...args); }
      get callbacks() { return this.__eiCbs ? [...this.__eiCbs] : []; }   // ExternalInterface callbacks the SWF registered (addCallback)
      _set(state, message, extra) { this.state = state; this.dataset.state = state; this.dispatchEvent(new CustomEvent('reflashed-state', { detail: Object.assign({ state, message }, extra) })); if (state === 'running') { this.dispatchEvent(new CustomEvent('ready')); this.dispatchEvent(new CustomEvent('playing')); if (this._paused) this.pause(); } }
      _overlay(html, cls) { this.ov.hidden = !html; this.ov.className = 'ov'; if (html) { this.ov.innerHTML = ''; if (typeof html === 'string') { const d = document.createElement('div'); d.className = cls || ''; d.textContent = html; this.ov.appendChild(d); } else this.ov.appendChild(html); } }
      _progress(msg, frac) { if (this.option('showLoading') === false) return this._overlay(null); const d = document.createElement('div'), b = document.createElement('div'), i = document.createElement('i'); d.textContent = msg; b.className = 'bar'; b.appendChild(i); i.style.width = Math.round((frac || 0) * 100) + '%'; const f = document.createDocumentFragment(); f.append(d, b); this._overlay(f); }
      _error(e) { const m = (e && e.message) || String(e); this._set('error', m); this._overlay('Flash content failed to load: ' + m, 'err'); if (cfg().verbose) console.error('[reflashed]', e); }
      _trace(t) { this.dispatchEvent(new CustomEvent('reflashed-trace', { detail: String(t).replace(/\n$/, '') })); }   // trace() output of the SWF (config trace: true, or ?astrace=1)
      _log(s) { if (/mmap addr|PPB_GetInterface/.test(s)) return; const m = /^\[NSLog\] ([\s\S]*)/.exec(s); if (m && !/^ *function-scope = /.test(m[1])) this._trace(m[1]); if (cfg().verbose) console.debug('[reflashed]', s.trimEnd()); if (this.onLog) this.onLog(s); }
      // an option: this player's config, its attribute, the page's config
      option(k) { const u = user()[k]; if (u !== undefined) return u; const own = this.config && this.config[k], a = kebab(k); return own !== undefined ? own : this.hasAttribute(a) && !PNAMES.includes(a) ? value(this.getAttribute(a)) : cfg()[k]; }
      // ---- the plug-in's own methods, on its <object>/<embed>: undefined before the movie runs. Frames count from 0; targets are "/" or "/clip/clip"
      _call(op, args) { const i = this.instance; if (!i || !i.player || i.player.stopped) return args && args.text ? null : undefined; return i.player.call(op, args); }
      GetVariable(name) { return this._call(1, { a: String(name), text: true }); }
      SetVariable(name, v) { this._call(2, { a: String(name), b: String(v) }); }
      GotoFrame(n) { this._call(3, { n }); }
      IsPlaying() { return this._call(6) === 1; }
      LoadMovie(layer, url) { this._call(11, { a: String(url), b: '_level' + (layer | 0) }); }
      Pan(x, y, mode) { this._call(9, { n: mode, v: [x, y] }); }   // mode 0: pixels, 1: percent
      PercentLoaded() { return this.instance ? 100 : 0; }
      Play() { this._call(4); }
      Rewind() { this._call(3, { n: 0 }); this._call(5); }
      SetZoomRect(left, top, right, bottom) { this._call(10, { v: [left, top, right, bottom] }); }   // twips
      StopPlay() { this._call(5); }
      Stop() { this._call(5); }
      TotalFrames() { return this._call(7); }
      Zoom(percent) { this._call(8, { n: percent }); }   // 0: the whole movie again
      TCallFrame(target, n) { this._call(29, { a: String(target), n }); }
      TCallLabel(target, label) { this._call(28, { a: String(target), b: String(label) }); }
      TCurrentFrame(target) { return this._call(20, { a: String(target) }); }
      TCurrentLabel(target) { return this._call(21, { a: String(target), text: true }); }
      TGetProperty(target, prop) { return this._call(26, { a: String(target), n: prop, text: true }); }
      TGetPropertyAsNumber(target, prop) { const s = this.TGetProperty(target, prop); return s === null ? NaN : +s; }
      TGotoFrame(target, n) { this._call(22, { a: String(target), n }); }
      TGotoLabel(target, label) { this._call(23, { a: String(target), b: String(label) }); }
      TPlay(target) { this._call(24, { a: String(target) }); }
      TSetProperty(target, prop, v) { this._call(27, { a: String(target), n: prop, b: String(v) }); }
      TStopPlay(target) { this._call(25, { a: String(target) }); }
      // load(src, { config, params }): src = URL string (resolved against the page) or { bytes: Uint8Array, name, url? } (url: where the bytes came from: loaderInfo.url, SharedObject folder). Honours autoplay config: may wait for a click.
      async load(src, opts = {}) {
        if (this.state === 'running' || this.state === 'starting') throw new Error('player already running (destroy() first)');
        for (const k of PNAMES) if (!(k in this.params) && k !== 'align' && this.hasAttribute(k)) this.params[k] = this.getAttribute(k);   // <reflashed-player allowscriptaccess=... flashvars=...>, as on <embed>
        if (host) await host.ready;   // the visitor's settings
        if (opts.config) this.config = Object.assign({}, this.config, opts.config);
        for (const k of PNAMES) for (const c of [this.config, cfg()]) for (const n of Object.keys(c)) if (n.toLowerCase() === k && k !== 'align' && c[n] !== null && c[n] !== undefined && (c === this.config || !(k in this.params))) this.params[k] = c[n];
        Object.assign(this.params, opts.params || {}); if (this.params.flashvars && typeof this.params.flashvars === 'object') this.params.flashvars = new URLSearchParams(this.params.flashvars).toString(); if (opts.swfBase) this.swfBase = opts.swfBase; this._fit();
        if (host && !(src && src.bytes) && await host.frame(this, new URL(src, location.href).href)) return this;
        try {
          this._set('loading', 'runtime'); this.backend = 'air'; this._progress('Loading Flash player...', 0.05); const rt = runtime(); rt.catch(() => {});
          let bytes, name; if (src && src.bytes) { bytes = src.bytes; name = src.name || 'movie.swf'; this.swfUrl = src.url ? new URL(src.url, location.href).href : null; } else {
            const u = new URL(src, location.href); this.swfUrl = u.href; name = (u.pathname.split('/').pop() || 'movie.swf').replace(/[^\w.\-]/g, '_'); if (!/\.swf$/i.test(name)) name += '.swf';
            if (u.search && !/(^|&)flashvars=/.test(u.search.slice(1))) { const q = u.search.slice(1); this.params.flashvars = this.params.flashvars ? this.params.flashvars + '&' + q : q; }   // Flash sees URL query vars in loaderInfo.parameters
            this._set('loading', 'swf'); this._progress('Loading ' + name + '...', 0.1); const r = await this._fetch(this._rewrite(u.href)); if (!r.ok) throw new Error(u.pathname + ': HTTP ' + r.status);
            const total = +r.headers.get('content-length') || 0, rd = r.body.getReader(), z = r.headers.get('content-encoding'); let n = 0, b = new Uint8Array(!z && total || 65536);   // read into one array: two copies of a big movie are a lot
            for (;;) { const { done, value } = await rd.read(); if (done) break; if (n + value.length > b.length) { const g = new Uint8Array(Math.max(2 * b.length, n + value.length)); g.set(b.subarray(0, n)); b = g; } b.set(value, n); n += value.length; if (total) this._progress('Loading ' + name + '...', 0.1 + 0.3 * n / total); }
            bytes = n === b.length ? b : b.slice(0, n); }
          this._again = !(src && src.bytes) && !host && typeof this.option('fetch') !== 'function' && /^https?:/.test(this.swfUrl) ? this._rewrite(this.swfUrl) : null;
          try { await sizeLib(); this._setSwfSize(await window.SwfSize.parse(bytes)); } catch (_) { /* keep the placeholder size */ }
          if (!this.swfBase) this.swfBase = this.params.base ? new URL(this.params.base, this.swfUrl || location.href).href.replace(/\/?$/, '/') : (this.swfUrl || location.href);
          await rt; this._bytes = bytes; this._name = name;
          const ap = this.option('autoplay'), auto = ap === 'on' || ap === true || (ap === 'auto' && (canAutoplay() || unclickable(this)));
          if (!auto) { this._set('ready', 'click to play'); const b = document.createElement('button'); b.className = 'play'; b.title = 'Click to play'; b.setAttribute('aria-label', 'Click to play'); const f = document.createDocumentFragment(); f.append(b); this._overlay(f);
            await new Promise((ok) => { this.ov.addEventListener('click', ok, { once: true }); this._playResolve = ok; }); }
          return await this.play();
        } catch (e) { this._error(e); throw e; }
      }
      async play() {
        if (this.state === 'running') return this; if (this.state === 'starting') return this._starting; if (!this._bytes && !this._again) throw new Error('nothing loaded');
        this._set('starting'); this._progress('Starting player (compiling, can take several seconds)...', 0.5);
        return (this._starting = serial(async () => { try { await this._start(); this._overlay(null); this._set('running', this._name); return this; } catch (e) { this._error(e); throw e; } }));
      }
      // urlRewrites: a function (url) -> url, or [[text or RegExp, replacement], ...]; http: addresses go over https: on an https: page (the browser refuses them otherwise)
      _fetch(u, init) { const f = this.option('fetch'); return typeof f === 'function' ? f(u, init) : host ? host.fetch(u, init) : fetch(u, init); }
      _rewrite(u) {
        const w = this.option('urlRewrites');
        if (typeof w === 'function') u = w(u) || u; else if (Array.isArray(w)) for (const [from, to] of w) { if (typeof from === 'string' ? u.includes(from) : from.test(u)) { u = u.replace(from, to); break; } }
        return location.protocol === 'https:' && /^http:/i.test(u) && this.option('upgradeToHttps') !== false && !/^http:\/\/(localhost|127\.0\.0\.1|\[::1\])[:/]/i.test(u) ? 'https:' + u.slice(5) : u;
      }
      _options() {   // what config says, as AIRPlayer.start's options
        const stuck = this.option('scriptStuck');   // AVM1's scripts over 15 seconds
        const o = {}, st = this.option('storage'), store = this.option('store'), cam = this.option('camera'), open = this.option('openUrl'), FS = () => window.FlashSettings;
        if (typeof stuck === 'function') o.scriptStuck = () => stuck({ url: this.swfUrl }); else if (stuck === 'stop' || stuck === 'continue') o.scriptStuck = () => stuck === 'stop';
        // the visitor's own "None" in the Settings panel stays
        if (st === 'allow' || typeof st === 'number') o.storageLimit = (u) => { const user = FS() ? FS().limitBytes(u) : 0; return user === 0 ? 0 : st === 'allow' || user < 0 ? -1 : Math.max(st, user); };
        else if (st === 'deny') o.storageLimit = () => 0;
        if (typeof st === 'function') o.storageRequest = (r) => Promise.resolve(st(r)).then((ok) => r.answer(!!ok), () => r.answer(false));
        if (store && typeof store === 'object') o.store = store; else if (store === 'none') o.store = null; else if (store === 'session') { try { o.store = window.sessionStorage; } catch (_) { o.store = null; } }
        if (cam === 'allow' || cam === 'deny') o.privacy = () => (cam === 'allow' && FS() && FS().privacy(this.swfUrl) === 'deny' ? 'deny' : cam);
        if (typeof cam === 'function') { let said = null; const no = () => FS() && FS().privacy(this.swfUrl) === 'deny'; o.privacy = () => (no() ? 'deny' : said || 'ask'); o.privacyRequest = (answer) => Promise.resolve().then(() => cam({ url: this.swfUrl })).then((ok) => { said = ok ? 'allow' : 'deny'; answer(!!ok); }, () => { said = 'deny'; answer(false); }); }
        if (typeof open === 'function') o.openURL = open; else if (open === 'deny') o.openURL = () => {}; else if (open === 'confirm') o.confirmURL = true;
        const gs = host ? host.settings : this.option('globalSettings'); if (typeof gs === 'function') o.globalSettings = gs;
        for (const k of ['socketProxy', 'fonts', 'pageUrl']) if (this.option(k)) o[k] = this.option(k);
        if (this.option('workers') === false) o.workers = false; if (this.option('contextMenu') === false) o.menu = false;
        o.rewriteUrl = (u) => this._rewrite(u); if (host) { o.fetch = host.fetch; o.compile = host.compile; o.assetSync = host.assetSync; o.asset = host.asset; } if (typeof this.option('fetch') === 'function') o.fetch = this.option('fetch'); return o;
      }
      async _start() {
        let bytes = this._bytes; if (!bytes) { const r = await this._fetch(this._again); if (!r.ok) throw new Error(this._again + ': HTTP ' + r.status); bytes = new Uint8Array(await r.arrayBuffer()); }   // started again after destroy()
        const name = this._name, params = Object.assign({}, this.params);
        if (this.canvas.dataset.used) { const n = this.canvas.cloneNode(false); delete n.dataset.used; n.width = VW; n.height = VH; this.canvas.replaceWith(n); this.canvas = n; }   // a stopped player's WebGL context is gone for good
        const c = this.canvas; c.dataset.used = '1';
        if (/^transparent$/i.test(params.wmode || '')) this.style.background = 'transparent';
        for (const k of Object.keys(params)) if (k.startsWith('__')) delete params[k];   // host-only keys are not forwarded to the guest (scale/salign ARE: Flash scales inside the view)
        const view = this._view() || { w: VW, h: VH, dpr: window.devicePixelRatio || 1 }; this._lastView = view;
        const Q = new URLSearchParams(location.search);
        {
          const fv = params.flashvars || '', [mod, sigs] = await Promise.all([airModule(), airSigs()]);
          const player = await window.AIRPlayer.start(c, { swf: bytes, swfAgain: this._again, swfUrl: this.swfUrl || this.swfBase || location.href, name, wasm: mod, sigs, assets: AS(''),
            size: () => { const v = this._lastView || view; return [v.w, v.h]; }, dpr: view.dpr, flashVars: fv, allowScriptAccess: params.allowscriptaccess, allowNetworking: params.allownetworking, allowFullScreen: params.allowfullscreen, allowFullScreenInteractive: params.allowfullscreeninteractive, fullscreenElement: this, quality: params.quality ? String(params.quality).toLowerCase() : undefined,
            ...this._options(), params: { scale: params.scale, salign: params.salign, bgcolor: params.bgcolor, menu: params.menu, wmode: params.wmode, base: params.base, play: params.play, loop: params.loop }, baseUrl: this.option('baseUrl') || document.baseURI, volume: this.volume,
            jit: !(this.option('jit') === false || Q.get('jit') === '0'), hwVideo: Q.get('hwvideo') === '0' ? false : Q.get('hwvideo') || this.option('hwVideo'), test: Q.has('test'), asTrace: !!this.option('trace') || Q.has('astrace'), keys: c, eiTarget: this, objectId: this.id || this.getAttribute('name') || '',
            log: (s) => this._log(s), verbose: cfg().verbose, onError: (e) => this._error(e) });
          if (this._again && bytes.length > 1 << 20) this._bytes = null;   // the player lets go of a big movie once it has read it
          this.instance = { backend: 'air', player, canvas: c }; this._fit(); }
      }
      // RGBA at backbuffer pixel (x, y) from the top-left, default the centre (tests)
      async probe(x, y) { const i = this.instance; if (!i) return null;
        const g = i.player.gl, cv = i.player.canvas, a = new Uint8Array(4); if (x === undefined) x = cv.width >> 1; if (y === undefined) y = cv.height >> 1; g.bindFramebuffer(g.READ_FRAMEBUFFER, null); g.readPixels(x, cv.height - 1 - y, 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); return Array.from(a); }
      destroy() { const i = this.instance; this.instance = null; const st = this.shadowRoot && this.shadowRoot.getElementById('flash-settings'); if (st) st.remove(); if (i) { try { i.player.stop(); } catch (_) {} } this._set('idle'); this._overlay(null); }
    }
    customElements.define(TAG, ReflashedPlayer);
  }
  define();   // <reflashed-player> in markup works without any object/embed on the page
  RF.createPlayer = (config) => { define(); const p = document.createElement(TAG); if (config) p.config = config; return p; };

  // ---- finding Flash content
  const low = (s) => (s || '').trim().toLowerCase(), swfUrl = (u) => !!u && /\.swf(?:$|[?#])/i.test(u.trim());
  const PNAMES = ['flashvars', 'bgcolor', 'allowscriptaccess', 'base', 'scale', 'salign', 'wmode', 'quality', 'menu', 'allowfullscreen', 'allowfullscreeninteractive', 'allownetworking', 'align', 'play', 'loop'];
  const kids = (el, sel) => [...el.children].filter((c) => c.matches(sel));
  function paramMap(el) { const m = {}; if (el.localName === 'embed') { for (const n of PNAMES.concat(['movie', 'src'])) if (el.hasAttribute(n)) m[n] = el.getAttribute(n); } else for (const p of kids(el, 'param')) { const n = low(p.getAttribute('name')); if (n && !(n in m)) m[n] = p.getAttribute('value') || ''; } return m; }
  const objUrl = (el) => { const m = paramMap(el); return el.localName === 'embed' ? el.getAttribute('src') : (m.movie || m.src || el.getAttribute('data') || null); };
  function isFlash(el) { const t = low(el.getAttribute('type')); if (t === MIME) return true; if (el.localName === 'embed') return swfUrl(el.getAttribute('src')); if (low(el.getAttribute('classid')) === CLSID) return true; return swfUrl(objUrl(el)); }
  const nested = (el) => [...el.querySelectorAll('object,embed')];
  function describe(el) {   // merge the element with nested flash objects/embeds (SWFObject: object > object, object > embed)
    const all = [el, ...nested(el).filter(isFlash)], P = {}; let url = null, w = null, h = null;
    for (const e of all) { const u = objUrl(e); if (!url && u) url = u; const m = paramMap(e); for (const k in m) if (!(k in P)) P[k] = m[k]; if (!w && e.getAttribute('width')) w = e.getAttribute('width'); if (!h && e.getAttribute('height')) h = e.getAttribute('height'); }
    return { url, P, w, h };
  }
  const cssSize = (v) => (v == null || v === '' ? null : /^\d+(\.\d+)?$/.test(v.trim()) ? v.trim() + 'px' : /^\d+(\.\d+)?(%|px|em|rem|vw|vh)$/.test(v.trim()) ? v.trim() : null);
  function replace(el) {
    const d = describe(el); if (!d.url) return null; define(); const pl = document.createElement(TAG), r = el.getBoundingClientRect();
    for (const a of ['id', 'name', 'class', 'title', 'style', 'align', 'hspace', 'vspace']) if (el.hasAttribute(a)) pl.setAttribute(a, el.getAttribute(a));   // id/name stay on the replacement: ExternalInterface lookups use them
    const w = cssSize(d.w) || cssSize(el.style.width) || (r.width && Math.round(r.width) !== 300 ? r.width + 'px' : null), h = cssSize(d.h) || cssSize(el.style.height) || (r.height && Math.round(r.height) !== 150 ? r.height + 'px' : null);   // 300 / 150 = the browser's default replaced-element size, not a requested one (so a CSS size of exactly 300 or 150 is ignored)   // none -> the SWF's size (header)
    if (w) pl.style.width = w; if (h) pl.style.height = h; const P = d.P;
    const bg = P.bgcolor && /^#?[0-9a-f]{3,8}$/i.test(P.bgcolor.trim()) ? (P.bgcolor.trim()[0] === '#' ? '' : '#') + P.bgcolor.trim() : null; if (low(P.wmode) === 'transparent') pl.style.background = 'transparent'; else if (bg) pl.style.background = bg;
    const params = {}; for (const k of PNAMES) if (P[k] != null) params[k] = P[k]; params.scale = low(P.scale) || undefined; if (!params.scale) delete params.scale;
    pl.original = el; pl.params = params; el.replaceWith(pl);
    const base = params.base; pl.load(new URL(d.url, document.baseURI).href, { swfBase: base ? new URL(base, document.baseURI).href : undefined }).catch((e) => { if (cfg().verbose) console.error('[reflashed]', e); });
    return pl;
  }
  function scan(rootNode) { if (RF.deactivated || cfg().polyfills === false) return; for (const el of (rootNode || document).querySelectorAll('object,embed')) { if (!el.isConnected || !isFlash(el)) continue; const out = el.parentElement && el.parentElement.closest('object'); if (out && out.isConnected && isFlash(out)) continue; replace(el); } }
  RF.scan = scan; RF.newest = () => RF.players[RF.players.length - 1] || null;

  // ---- activation
  if (!RF.deactivated) {
    if (cfg().spoofPlugin !== false) spoofPlugin();
    if (cfg().preloadRuntime !== false && !host) css(JS('vendor/7css/7.scoped.css'));
    let t = 0; const later = () => { clearTimeout(t); t = setTimeout(() => scan(), 10); };
    const go = () => { scan(); new MutationObserver((ms) => { for (const m of ms) for (const n of m.addedNodes) if (n.nodeType === 1 && (/^(object|embed)$/.test(n.localName) || n.querySelector('object,embed'))) { later(); return; } }).observe(document.documentElement, { childList: true, subtree: true }); };
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', go, { once: true }); else go();
  }
  RF.polyfill = () => { RF.deactivated = null; scan(); };
})();
