// flashwasm.js - drop-in polyfill: Adobe Flash Player 32 as WebAssembly, like Ruffle's web polyfill. One tag:  <script src="https://host/flashwasm.js"></script>
// It finds <object>/<embed> Flash content (also added later), replaces each with a <flash-wasm-player> element and plays the SWF. It does nothing when real Flash is installed.
// Config (before the script tag): window.FlashWasm = { config: { polyfills: true, autoplay: 'auto'|'on'|'off', publicPath: 'https://host/dir/', spoofPlugin: true, backend: 'auto'|'jspi'|'threads', engine: 'auto'|'air'|'fp32', ... } }
// engine 'air': the AIR 32 runtime build (assets/air_player.wasm, gl_extra.json, fonts/; js/air/*.js): no JSPI or threads needed; 'auto' uses it when the Flash 32 build cannot run.
// Assets are located relative to this script (document.currentScript) or config.publicPath:  <publicPath>js/*.js  <publicPath>assets/{flash.wasm,flash_t.wasm,pp.elf,pp.json,got.json,gles2_sigs.json}[.br]. See docs/HOWTO.md.
(function () {
  'use strict';
  if (window.FlashWasm && window.FlashWasm.__loaded) return;
  const FW = window.FlashWasm = window.FlashWasm || {};
  const MIME = 'application/x-shockwave-flash', CLSID = 'clsid:d27cdb6e-ae6d-11cf-96b8-444553540000', TAG = 'flash-wasm-player', VW = 320, VH = 240;   // VW x VH: placeholder box until the SWF header is read (then: SWF size, or the embed's width/height)
  const DEFAULTS = { polyfills: true, autoplay: 'auto', publicPath: null, spoofPlugin: true, backend: 'auto', engine: 'auto', jit: null, verbose: false, preloadRuntime: true };
  FW.config = Object.assign({}, DEFAULTS, FW.config || {});
  FW.__loaded = true; FW.version = '0.1.0'; FW.players = []; FW.TAG = TAG;
  const cfg = () => FW.config;
  const scriptUrl = (document.currentScript && document.currentScript.src) || (() => { const s = [...document.scripts].reverse().find((x) => /flashwasm[^/]*\.js(\?|$)/.test(x.src)); return s ? s.src : location.href; })();
  const root = () => new URL(cfg().publicPath ? String(cfg().publicPath).replace(/\/?$/, '/') : '.', cfg().publicPath ? location.href : scriptUrl).href;
  const JS = (n) => root() + 'js/' + n, AS = (n) => root() + 'assets/' + n;

  // ---- real Flash detection (as Ruffle): navigator.plugins['Shockwave Flash'] / mimeTypes[...].enabledPlugin that is not our own spoof
  const realFlash = () => { try { const p = navigator.plugins && navigator.plugins['Shockwave Flash'], m = navigator.mimeTypes && navigator.mimeTypes[MIME];
    return !!((p && !p.__flashwasm) || (m && m.enabledPlugin && !m.enabledPlugin.__flashwasm)); } catch (_) { return false; } };
  const hadFlash = realFlash();
  FW.deactivated = hadFlash ? 'Flash Player is installed' : (cfg().polyfills === false ? 'config.polyfills=false' : null);
  // Make plugin sniffing scripts (swfobject) believe Flash 32 exists, so they embed instead of showing "get Flash" text.
  function spoofPlugin() { try {
    const mt = { type: MIME, suffixes: 'swf', description: 'Shockwave Flash' }, pl = { name: 'Shockwave Flash', description: 'Shockwave Flash 32.0 r0', filename: 'flashwasm.js', length: 1, 0: mt, __flashwasm: true, item: (i) => (i === 0 ? mt : null), namedItem: (n) => (n === MIME ? mt : null) }; mt.enabledPlugin = pl;
    const wrap = (real, key, ours, name) => new Proxy(real, { get(t, k) { if (k === name || k === String(t.length)) return ours; if (k === 'length') return t.length + 1; if (k === 'namedItem') return (n) => (n === name ? ours : t.namedItem(n)); if (k === 'item') return (i) => (i === t.length ? ours : t.item(i)); const v = Reflect.get(t, k, t); return typeof v === 'function' ? v.bind(t) : v; } });
    Object.defineProperty(navigator, 'plugins', { configurable: true, get: () => wrap(Object.getPrototypeOf(navigator).__lookupGetter__('plugins').call(navigator), 'plugins', pl, 'Shockwave Flash') });
    Object.defineProperty(navigator, 'mimeTypes', { configurable: true, get: () => wrap(Object.getPrototypeOf(navigator).__lookupGetter__('mimeTypes').call(navigator), 'mimeTypes', mt, MIME) }); } catch (_) {} }

  // ---- backend (same rule as the old index.html): JSPI default; threads when JSPI is missing and the page is cross-origin isolated, or forced (?threads=1 / config.backend)
  // engine 'air' (config.engine / ?engine=air / backend 'air'): the AIR 32 runtime build (assets/air_player.wasm), which
  // needs neither JSPI nor threads, so it is also what a browser with neither gets ('auto')
  function pickBackend() {
    const Q = new URLSearchParams(location.search), hasJspi = typeof WebAssembly !== 'undefined' && WebAssembly.Suspending && WebAssembly.promising;
    if (cfg().engine === 'air' || cfg().backend === 'air' || Q.get('engine') === 'air') return 'air';
    const iso = typeof SharedArrayBuffer !== 'undefined' && self.crossOriginIsolated && typeof OffscreenCanvas !== 'undefined', b = cfg().backend;
    const wantT = b === 'threads' || (b === 'auto' && Q.get('threads') === '1' && Q.get('jspi') !== '1'), wantJ = b === 'jspi' || (b === 'auto' && Q.get('jspi') === '1');
    if (iso && (wantT || (!hasJspi && !wantJ))) return 'threads'; if (hasJspi) return 'jspi';
    if (cfg().engine !== 'fp32') return 'air';
    throw new Error('This browser lacks WebAssembly JSPI (Chrome/Edge 137+, Firefox 153+) and the page is not cross-origin isolated (SharedArrayBuffer needs Cross-Origin-Opener-Policy: same-origin and Cross-Origin-Embedder-Policy: require-corp).');
  }

  // ---- runtime loading (memoised per backend)
  const loaded = {};
  const once = (k, f) => loaded[k] || (loaded[k] = f().catch((e) => { delete loaded[k]; throw e; }));
  const script = (u) => once('s:' + u, () => new Promise((ok, no) => { const e = document.createElement('script'); e.src = u; e.onload = ok; e.onerror = () => no(new Error('cannot load ' + u)); document.head.appendChild(e); }));
  const css = (u) => once('c:' + u, () => new Promise((ok) => { const l = document.createElement('link'); l.rel = 'stylesheet'; l.href = u; l.onload = l.onerror = ok; document.head.appendChild(l); }));
  function runtime(backend) { return once('rt:' + backend, async () => { css(JS('vendor/7css/7.scoped.css')); await script(JS('ctxmenu.js'));
    if (backend === 'threads') { await script(JS('pp_t_host.js')); return; }
    if (backend === 'air') { for (const n of ['swfsize.js', 'gles2.js', 'air/airgl.js', 'air/airglyphs.js', 'air/airsettings.js', 'air/airhost.js', 'air/airplayer.js']) await script(JS(n)); return; }
    for (const n of ['gles2.js', 'player.js', 'jit.js', 'pp.js']) await script(JS(n)); }); }
  const sizeLib = () => script(JS('swfsize.js'));   // SwfSize.parse(bytes): FrameSize from the SWF header
  // JSPI backend: one compiled module shared by every player on the page (instances still get their own memory/state); streaming compile needs the server to send the .br as Content-Encoding (serve.py does)
  // AIR engine: the compiled module and the GL signature tables, shared by every player on the page
  const airModule = () => once('airwasm', async () => { const r = await fetch(AS('air_player.wasm')); if (!r.ok) throw new Error('air_player.wasm: HTTP ' + r.status + (cfg().engine === 'air' ? '' : ' (the AIR engine is used because this browser lacks WebAssembly JSPI and the page is not cross-origin isolated)'));
    return WebAssembly.compileStreaming ? WebAssembly.compileStreaming(r).catch(async () => WebAssembly.compile(await (await fetch(AS('air_player.wasm'))).arrayBuffer())) : WebAssembly.compile(await r.arrayBuffer()); });
  const airSigs = () => once('airsigs', async () => { const [a, b] = await Promise.all([fetch(AS('gles2_sigs.json')).then((r) => r.json()), fetch(AS('gl_extra.json')).then((r) => r.json())]); return { ...a, ...b }; });
  const sharedModule = () => once('wasm', async () => { const r = await fetch(AS('flash.wasm')); if (!r.ok) throw new Error('flash.wasm: HTTP ' + r.status); return WebAssembly.compileStreaming(r); });
  let chain = Promise.resolve();   // players start one after another (each instance needs ~hundreds of MB while starting)
  const serial = (f) => { const p = chain.then(f); chain = p.catch(() => {}); return p; };
  const canAutoplay = () => { try { if (navigator.userActivation && navigator.userActivation.hasBeenActive) return true; const c = new (window.AudioContext || window.webkitAudioContext)(), ok = c.state === 'running'; c.close(); return ok; } catch (_) { return true; } };

  // ---- the player element
  const CSS = ':host{display:inline-block;position:relative;overflow:hidden;background:#000;vertical-align:top;line-height:0;max-width:100%}:host([hidden]){display:none}.stage{position:absolute;inset:0;display:flex;align-items:center;justify-content:center}canvas{display:block;outline:none;width:100%;height:100%}' +
    '.ov{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;font:14px/1.3 sans-serif;color:#fff;background:rgba(0,0,0,.65);text-align:center;padding:8px;box-sizing:border-box;overflow:auto;cursor:default}.ov[hidden]{display:none}' +
    '.play{width:72px;height:72px;border-radius:50%;border:0;background:#2a7de1;cursor:pointer;position:relative}.play:after{content:"";position:absolute;left:28px;top:20px;border-style:solid;border-width:16px 0 16px 26px;border-color:transparent transparent transparent #fff}' +
    '.bar{width:60%;max-width:240px;height:6px;background:#444;margin-top:10px;border-radius:3px;overflow:hidden}.bar i{display:block;height:100%;width:0;background:#4aa3ff}.err{color:#ffb4b4;max-width:90%;word-break:break-word}';
  function define() {
    if (customElements.get(TAG)) return;
    class FlashWasmPlayer extends HTMLElement {
      constructor() {
        super(); this.state = 'idle'; this._lastView = null; this.instance = null; this.swfUrl = null; this.params = {}; this.onLog = null;
        // Hooks for the ExternalInterface / LocalConnection / JS-API work (not implemented yet): callbacks registered by the guest or the page hang off this object; `instance` is the running backend object.
        this._vol = 1; this._paused = false;
        const sr = this.attachShadow({ mode: 'open' }); sr.innerHTML = '<style>' + CSS + '</style><div class="stage"><canvas width="' + VW + '" height="' + VH + '" tabindex="0"></canvas></div><div class="ov" hidden></div>';
        this.canvas = sr.querySelector('canvas'); this.ov = sr.querySelector('.ov'); this._ro = new ResizeObserver(() => this._fit()); this._ro.observe(this);
      }
      connectedCallback() { if (!this._init) { this._init = true; FW.players.push(this);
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
      _fit() { const v = this._view(); if (!v) return; const i = this.instance, o = this._lastView; if (o && o.w === v.w && o.h === v.h && o.dpr === v.dpr) return; this._lastView = v; if (i && i.pp) i.pp.setView(v.w, v.h, v.dpr); else if (i && i.handle) i.handle.setView(v.w, v.h, v.dpr); else if (i && i.player) i.player.resize(); this.dispatchEvent(new CustomEvent('flashwasm-resize', { detail: v })); }
      // ---- JavaScript API (Session 49). Events: flashwasm-state (detail.state), 'loadedmetadata' (SWF header read: .metadata), 'ready' (player running), 'flashwasm-callback' (AS3 addCallback seen, detail.name), 'flashwasm-resize'.
      // ExternalInterface callbacks registered by the SWF appear as methods of this element (el.myCallback(args) -> return value); callExternal(name, ...args) calls any of them by name.
      get readyState() { return { idle: 0, loading: 1, ready: 2, starting: 3, running: 4, error: -1 }[this.state] ?? 0; }   // 0 idle, 1 loading, 2 loaded (waiting for click), 3 starting, 4 running, -1 error
      get metadata() { return this.swfSize || null; }
      get isPlaying() { return this.state === 'running' && !this._paused; }
      get volume() { return this._vol; } set volume(v) { v = Math.max(0, Math.min(1, +v)); if (v !== v) return; this._vol = v; const i = this.instance; if (i && i.pp) i.pp.volume = v; else if (i && i.handle && i.handle.setVolume) i.handle.setVolume(v); this.dispatchEvent(new CustomEvent('volumechange')); }
      pause() { this._paused = true; const i = this.instance; if (i && i.player) i.player.pause(); else if (i && i.pp) i.pp.pause(); else if (i && i.handle && i.handle.pause) i.handle.pause(); this.dispatchEvent(new CustomEvent('pause')); }
      resume() { this._paused = false; const i = this.instance; if (i && i.player) i.player.resume(); else if (i && i.pp) i.pp.resume(); else if (i && i.handle && i.handle.resume) i.handle.resume(); this.dispatchEvent(new CustomEvent('playing')); }
      callExternal(name, ...args) { const i = this.instance; if (i && i.handle && i.handle.callExternal) return i.handle.callExternal(name, args);   // threads: Promise
        if (i && i.player) { if (typeof this[name] !== 'function') throw new Error('no ExternalInterface callback ' + name); return this[name](...args); }
        if (!i || !i.pp) throw new Error('player not running (or backend without ExternalInterface)'); return i.pp.callExternal(name, args); }
      get callbacks() { const i = this.instance; if (i && i.handle && i.handle.eiCbs) return [...i.handle.eiCbs]; return i && i.pp && i.pp.eiCbs ? [...i.pp.eiCbs] : []; }
      _set(state, message, extra) { this.state = state; this.dataset.state = state; this.dispatchEvent(new CustomEvent('flashwasm-state', { detail: Object.assign({ state, message }, extra) })); if (state === 'running') { this.dispatchEvent(new CustomEvent('ready')); this.dispatchEvent(new CustomEvent('playing')); if (this._paused) this.pause(); } }
      _overlay(html, cls) { this.ov.hidden = !html; this.ov.className = 'ov'; if (html) { this.ov.innerHTML = ''; if (typeof html === 'string') { const d = document.createElement('div'); d.className = cls || ''; d.textContent = html; this.ov.appendChild(d); } else this.ov.appendChild(html); } }
      _progress(msg, frac) { const d = document.createElement('div'), b = document.createElement('div'), i = document.createElement('i'); d.textContent = msg; b.className = 'bar'; b.appendChild(i); i.style.width = Math.round((frac || 0) * 100) + '%'; const f = document.createDocumentFragment(); f.append(d, b); this._overlay(f); }
      _error(e) { const m = (e && e.message) || String(e); this._set('error', m); this._overlay('Flash content failed to load: ' + m, 'err'); if (cfg().verbose) console.error('[flashwasm]', e); }
      _trace(t) { this.dispatchEvent(new CustomEvent('flashwasm-trace', { detail: String(t).replace(/\n$/, '') })); }   // trace() output of the SWF
      _log(s) { if (/mmap addr|PPB_GetInterface/.test(s)) return; const m = /^\[trace\] ([\s\S]*)/.exec(s); if (m) this._trace(m[1]); if (cfg().verbose) console.debug('[flashwasm]', s.trimEnd()); if (this.onLog) this.onLog(s); }
      // load(src): src = URL string (resolved against the page) or { bytes: Uint8Array, name }. Honours autoplay config: may wait for a click.
      async load(src, opts = {}) {
        if (this.state === 'running' || this.state === 'starting') throw new Error('player already running (destroy() first)');
        Object.assign(this.params, opts.params || {}); if (opts.swfBase) this.swfBase = opts.swfBase; this._fit();
        try {
          this._set('loading', 'runtime'); this.backend = pickBackend(); this._progress('Loading Flash player...', 0.05); const rt = runtime(this.backend); rt.catch(() => {});
          let bytes, name; if (src && src.bytes) { bytes = src.bytes; name = src.name || 'movie.swf'; this.swfUrl = null; } else {
            const u = new URL(src, location.href); this.swfUrl = u.href; name = (u.pathname.split('/').pop() || 'movie.swf').replace(/[^\w.\-]/g, '_'); if (!/\.swf$/i.test(name)) name += '.swf';
            if (u.search && !/(^|&)flashvars=/.test(u.search.slice(1))) { const q = u.search.slice(1); this.params.flashvars = this.params.flashvars ? this.params.flashvars + '&' + q : q; }   // Flash sees URL query vars in loaderInfo.parameters
            this._set('loading', 'swf'); this._progress('Loading ' + name + '...', 0.1); const r = await fetch(u.href); if (!r.ok) throw new Error(u.pathname + ': HTTP ' + r.status);
            const total = +r.headers.get('content-length') || 0, rd = r.body.getReader(), parts = []; let n = 0; for (;;) { const { done, value } = await rd.read(); if (done) break; parts.push(value); n += value.length; if (total) this._progress('Loading ' + name + '...', 0.1 + 0.3 * n / total); }
            bytes = new Uint8Array(n); let o = 0; for (const p of parts) { bytes.set(p, o); o += p.length; } }
          try { await sizeLib(); this._setSwfSize(await window.SwfSize.parse(bytes)); } catch (_) { /* keep the placeholder size */ }
          if (!this.swfBase) this.swfBase = this.params.base ? new URL(this.params.base, this.swfUrl || location.href).href.replace(/\/?$/, '/') : (this.swfUrl || location.href);
          await rt; this._bytes = bytes; this._name = name;
          const ap = cfg().autoplay, auto = ap === 'on' || ap === true || (ap === 'auto' && canAutoplay());
          if (!auto) { this._set('ready', 'click to play'); const b = document.createElement('button'); b.className = 'play'; b.title = 'Click to play'; b.setAttribute('aria-label', 'Click to play'); const f = document.createDocumentFragment(); f.append(b); this._overlay(f);
            await new Promise((ok) => { this.ov.addEventListener('click', ok, { once: true }); this._playResolve = ok; }); }
          return await this.play();
        } catch (e) { this._error(e); throw e; }
      }
      async play() {
        if (this.state === 'running') return this; if (this.state === 'starting') return this._starting; if (!this._bytes) throw new Error('nothing loaded');
        this._set('starting'); this._progress('Starting player (compiling, can take several seconds)...', 0.5);
        return (this._starting = serial(async () => { try { await this._start(); this._overlay(null); this._set('running', this._name); return this; } catch (e) { this._error(e); throw e; } }));
      }
      async _start() {
        const bytes = this._bytes, name = this._name, params = Object.assign({}, this.params), c = this.canvas;
        for (const k of Object.keys(params)) if (k.startsWith('__')) delete params[k];   // host-only keys are not forwarded to the guest (scale/salign ARE: Flash scales inside the view)
        const view = this._view() || { w: VW, h: VH, dpr: window.devicePixelRatio || 1 }; this._lastView = view;
        const Q = new URLSearchParams(location.search);
        if (this.backend === 'threads') {
          const buf = bytes.slice().buffer, search = '?threads=8&jit=' + ((cfg().jit === false || Q.get('jit') === '0') ? '0' : '1') + '&' + location.search.slice(1).replace(/(^|&)(jit|threads|jspi)=[^&]*/g, '');
          let up; const started = new Promise((ok) => { up = ok; }), h = await startThreaded({ canvas: c, swf: buf, name, worker: JS('pp_worker.js'), wasm: AS('flash_t.wasm'), base: AS(''), search, params, swfBase: this.swfBase, view, fitCss: true, eiElement: this, onlog: (s) => this._log(s), onstarted: () => up() }); await started;
          this.instance = { backend: 'threads', handle: h, canvas: c }; if (this._vol !== 1 && h.setVolume) h.setVolume(this._vol); this._fit(); return; }
        if (this.backend === 'air') {
          const fv = params.flashvars || '', [mod, sigs] = await Promise.all([airModule(), airSigs()]);
          const player = await window.AIRPlayer.start(c, { swf: bytes, swfUrl: this.swfUrl || this.swfBase || location.href, name, wasm: mod, sigs, assets: AS(''),
            size: () => { const v = this._lastView || view; return [v.w, v.h]; }, dpr: view.dpr, flashVars: fv, quality: params.quality ? String(params.quality).toLowerCase() : undefined,
            jit: !(cfg().jit === false || Q.get('jit') === '0'), test: Q.has('test'), keys: c, eiTarget: this, objectId: this.id || this.getAttribute('name') || '',
            log: (s) => this._log(s), verbose: cfg().verbose, onError: (e) => this._error(e) });
          this.instance = { backend: 'air', player, canvas: c }; this._fit(); return; }
        const pp = new PepperPlayer(c, { base: AS(''), elfName: 'pp.elf', jsonName: 'pp.json', wmode: 'direct', log: (s) => this._log(s) });
        pp.eiElement = this; pp.volume = this._vol; pp.wasmModule = await sharedModule(); pp.params = params; pp.swfBase = this.swfBase; pp.onTrace = (t) => this._trace(t); pp.view = view; pp.fitCss = true; await pp.load(); pp.attach && pp.attach(); await pp.startPP(bytes, name);
        this.instance = { backend: 'jspi', pp, canvas: c }; this._fit();
      }
      // RGBA at backbuffer pixel (x, y) from the top-left, default the centre (tests)
      async probe(x, y) { const i = this.instance; if (!i) return null; if (i.backend === 'threads') return (await i.handle.probe(x, y)).px;
        if (i.backend === 'air') { const g = i.player.gl, cv = i.player.canvas, a = new Uint8Array(4); if (x === undefined) x = cv.width >> 1; if (y === undefined) y = cv.height >> 1; g.bindFramebuffer(g.READ_FRAMEBUFFER, null); g.readPixels(x, cv.height - 1 - y, 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); return Array.from(a); } try { const g = i.pp.gl, a = new Uint8Array(4), cv = i.pp.canvas; if (x === undefined) x = cv.width >> 1; if (y === undefined) y = cv.height >> 1; g.readPixels(x, cv.height - 1 - y, 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); return Array.from(a); } catch (_) { return null; } }
      destroy() { const i = this.instance; this.instance = null; if (i) { try { if (i.backend === 'air') i.player.stop(); else if (i.backend === 'threads') i.handle.terminate(); else { i.pp.running = false; if (i.pp.lcBC) { i.pp.lcBC.close(); i.pp.lcBC = null; } } } catch (_) {} } this._set('idle'); this._overlay(null); }
    }
    customElements.define(TAG, FlashWasmPlayer);
  }
  define();   // <flash-wasm-player> in markup works without any object/embed on the page
  FW.createPlayer = () => { define(); return document.createElement(TAG); };

  // ---- finding Flash content
  const low = (s) => (s || '').trim().toLowerCase(), swfUrl = (u) => !!u && /\.swf(?:$|[?#])/i.test(u.trim());
  const PNAMES = ['flashvars', 'bgcolor', 'allowscriptaccess', 'base', 'scale', 'salign', 'wmode', 'quality', 'menu', 'allowfullscreen', 'allownetworking', 'align'];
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
    const params = {}; for (const k of PNAMES) if (P[k] != null && k !== 'wmode') params[k] = P[k]; params.scale = low(P.scale) || undefined; if (!params.scale) delete params.scale;
    pl.original = el; pl.params = params; el.replaceWith(pl);
    const base = params.base; pl.load(new URL(d.url, document.baseURI).href, { swfBase: base ? new URL(base, document.baseURI).href : undefined }).catch((e) => { if (cfg().verbose) console.error('[flashwasm]', e); });
    return pl;
  }
  function scan(rootNode) { if (FW.deactivated) return; for (const el of (rootNode || document).querySelectorAll('object,embed')) { if (!el.isConnected || !isFlash(el)) continue; const out = el.parentElement && el.parentElement.closest('object'); if (out && out.isConnected && isFlash(out)) continue; replace(el); } }
  FW.scan = scan; FW.newest = () => FW.players[FW.players.length - 1] || null;

  // ---- activation
  if (!FW.deactivated) {
    if (cfg().spoofPlugin !== false) spoofPlugin();
    if (cfg().preloadRuntime !== false) { try { const b = pickBackend(); if (b === 'jspi') { css(JS('vendor/7css/7.scoped.css')); } } catch (_) {} }
    let t = 0; const later = () => { clearTimeout(t); t = setTimeout(() => scan(), 10); };
    const go = () => { scan(); new MutationObserver((ms) => { for (const m of ms) for (const n of m.addedNodes) if (n.nodeType === 1 && (/^(object|embed)$/.test(n.localName) || n.querySelector('object,embed'))) { later(); return; } }).observe(document.documentElement, { childList: true, subtree: true }); };
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', go, { once: true }); else go();
  }
  FW.polyfill = () => { FW.deactivated = null; scan(); };
})();
