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
  const DEFAULTS = { polyfills: true, favorFlash: true, autoplay: 'auto', publicPath: null, spoofPlugin: true, jit: null, hwVideo: true, verbose: false, trace: false,
    // what the movie may do: its site's SharedObjects ('ask' as Flash Player over 100 KB, 'allow', 'deny' or a number of bytes; kept in store: 'local', 'session' or 'none'), camera and
    // microphone ('ask', 'allow', 'deny'), links ('allow', 'confirm', 'deny' or a function), TCP and RTMP (a WebSocket proxy: tools/socketproxy.js), Workers
    storage: 'ask', store: 'local', camera: 'ask', openUrl: 'allow', socketProxy: null, workers: true,
    urlRewrites: null, upgradeToHttps: true, fonts: null, contextMenu: true, globalSettings: null, volume: 1, forceScale: false, forceAlign: false, letterbox: 'off', frameRate: null, playerVersion: null, scriptSeconds: null, wheel: null, gamepad: null, showLoading: true, baseUrl: null, scriptStuck: 'ask',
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
  function runtime() { return once('rt', async () => { if (host) return host.scripts(); await script(JS('ctxmenu.js'));
    for (const n of ['swfsize.js', 'gles2.js', 'air/airgl.js', 'air/airglyphs.js', 'air/airsettings.js', 'air/aircapture.js', 'air/airhost.js', 'air/airplayer.js']) await script(JS(n)); }); }
  const sizeLib = () => (host ? runtime() : script(JS('swfsize.js')));   // SwfSize.parse(bytes): FrameSize from the SWF header
  // the compiled module and the GL signature tables, shared by every player on the page
  // two builds: air_player.wasm uses wasm tail calls (Chrome 112+, Firefox 121+); air_player_nt.wasm has
  // none (Chrome 95-111, Firefox 100-120, Safari; about 6-10% slower). A one-function module with return_call tells them apart.
  const tailCalls = () => { try { return WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 6, 1, 4, 0, 18, 0, 11])); } catch (e) { return false; } };
  // Safari's engine gets the second one always: its versions 18 to 26.0 crash now and then in tail calls, inside JavaScriptCore (docs/NOTES.md, Session 96)
  const airWasmName = () => (tailCalls() && !/^Apple/.test(navigator.vendor) ? 'air_player.wasm' : 'air_player_nt.wasm');
  // what the player cannot do without, said in words rather than by the compiler: [1, 4 ...] a try block, [1, 5 ...] an i8x16.popcnt
  const NEEDS = 'Reflashed needs a newer browser: Chrome or Edge 95, Firefox 100, Safari 16.4, or later.';
  const old = () => { const v = (a) => { try { return WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, ...a])); } catch (e) { return false; } };
    return !v([1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 8, 1, 6, 0, 6, 64, 25, 11, 11]) || !v([1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11]); };
  // its download, for the loading screens: counted on a copy of the answer (compiling the answer itself keeps the browser's cache of compiled code).
  // A compressed answer does not say how long it gets; tools/make_site.sh writes that here
  const WASM_BYTES = { 'air_player.wasm': 13767192, 'air_player_nt.wasm': 13757652 }, wasm = { n: 0, total: 0, t: 0, done: false }, tick = () => { for (const p of RF.players) if (p._load) p._progress(); };
  const count = async (r) => { const d = r.body.getReader(); for (let last = 0; ;) { const { done, value } = await d.read(); if (done) break; wasm.n += value.length; const t = performance.now(); if (t - last > 80) { last = t; tick(); } } if (!wasm.total) wasm.total = wasm.n; tick(); };
  const airModule = () => once('airwasm', async () => { const m = await getModule(); wasm.done = true; tick(); return m; });
  const getModule = async () => { if (old()) throw new Error(NEEDS); const n = airWasmName(); if (host) return host.module(n); wasm.n = 0; wasm.t = performance.now(); const r = await fetch(AS(n)); if (!r.ok) throw new Error(n + ': HTTP ' + r.status);
    wasm.total = WASM_BYTES[n] || (!r.headers.get('content-encoding') && +r.headers.get('content-length')) || 0; count(r.clone()).catch(() => {});
    return WebAssembly.compileStreaming ? WebAssembly.compileStreaming(r).catch(async () => WebAssembly.compile(await (await fetch(AS(n))).arrayBuffer())) : WebAssembly.compile(await r.arrayBuffer()); };
  const airSigs = () => once('airsigs', async () => { const [a, b] = await Promise.all(host ? ['gles2_sigs.json', 'gl_extra.json'].map((n) => host.asset(n).then((t) => JSON.parse(new TextDecoder().decode(t)))) : [fetch(AS('gles2_sigs.json')).then((r) => r.json()), fetch(AS('gl_extra.json')).then((r) => r.json())]); return { ...a, ...b }; });
  let chain = Promise.resolve();   // players start one after another (each instance needs ~hundreds of MB while starting)
  let starting = 0; const serial = (f) => { starting++; const p = chain.then(f).finally(() => { starting--; }); chain = p.catch(() => {}); return p; };
  // a movie no visitor can click (tiny, outside the page, transparent) is there for the page's scripts: it starts at once, as in Flash; its sound still waits for a gesture
  const unclickable = (el) => {
    const r = el.getBoundingClientRect(); if (!el.getClientRects().length) return false; if (r.width < 16 || r.height < 16 || r.right + scrollX <= 0 || r.bottom + scrollY <= 0) return true;
    const c = getComputedStyle(el); if (c.pointerEvents === 'none' || c.visibility === 'hidden') return true;
    for (let e = el; e; e = e.parentElement || (e.getRootNode() || {}).host) if (getComputedStyle(e).opacity === '0') return true; return false;
  };
  const canAutoplay = () => { try { if (navigator.userActivation && navigator.userActivation.hasBeenActive) return true; if (navigator.getAutoplayPolicy) return navigator.getAutoplayPolicy('audiocontext') === 'allowed'; const c = new (window.AudioContext || window.webkitAudioContext)(), ok = c.state === 'running'; c.close(); return ok; } catch (_) { return true; } };

  // ---- the player element
  const CSS = ':host{display:inline-block;position:relative;overflow:hidden;background:#000;vertical-align:top;line-height:0;max-width:100%}:host([hidden]){display:none}.stage{position:absolute;inset:0;display:flex;align-items:center;justify-content:center}canvas,.ov{-webkit-user-select:none;user-select:none}.err{-webkit-user-select:text;user-select:text;cursor:text}canvas{display:block;outline:none;width:100%;height:100%}' +
    // the start, loading and error screens. Sizes come from the player's own (container queries): the text needs room under or beside the button,
    // and a tiny movie has the button alone, whole. Below, an i-element turns: a transform goes on while the player's start keeps the page busy
    '.ov{direction:ltr;letter-spacing:normal;word-spacing:normal;text-transform:none;text-indent:0;text-shadow:none;white-space:normal;position:absolute;inset:0;container-type:size;font:13px/1.35 "Segoe UI",system-ui,sans-serif;color:#fff;background:radial-gradient(circle at 50% 45%,#15301f,#070d09 75%);cursor:default;overflow:hidden}.ov[hidden]{display:none}.ov.play{cursor:pointer}' +
    '.ov.out{pointer-events:none}.ov.first .scr{animation:in .25s .12s both}@keyframes in{from{opacity:0}}@keyframes turn{to{transform:rotate(1turn)}}' +
    '.scr{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;box-sizing:border-box}.txt{display:none;min-width:0;max-width:100%}.t,.d{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.t{font-weight:600}.d{font-size:12px;color:#a9c4b2;font-variant-numeric:tabular-nums;}.d:empty{display:none}' +
    '.btn{all:unset;box-sizing:border-box;flex:none;position:relative;width:min(76px,84cqmin);height:min(76px,84cqmin);border-radius:50%;transition:transform .15s}.btn:before{content:"";position:absolute;inset:9%;border-radius:50%;background:radial-gradient(circle at 34% 24%,#21b85a,#01752b 48%,#053a18);box-shadow:0 2px 10px rgba(0,0,0,.5);transition:filter .15s}' +
    '.ov.play:hover .btn{transform:scale(1.07)}.ov.play:hover .btn:before{filter:brightness(1.2)}.ov.play:active .btn{transform:scale(.97)}.btn:focus-visible{outline:2px solid #7dffab;outline-offset:1px}.ov.load .btn:before{background:#0b2114;box-shadow:none}.ov.err .btn:before{background:radial-gradient(circle at 34% 24%,#e25b4a,#a3261b 55%,#4d0f0a)}' +
    'svg{position:absolute;inset:0;width:100%;height:100%;display:block}circle{fill:none;stroke-width:5}.ring{stroke:#fff;opacity:.16}.val{stroke:#2fd46d;stroke-linecap:round;transform:rotate(-90deg);transform-origin:50% 50%;transition:stroke-dashoffset .3s}.tri,.bang{fill:#fff}text{fill:#fff;font:600 25px "Segoe UI",system-ui,sans-serif;text-anchor:middle}' +
    '.spin{display:none;position:absolute;inset:0;border-radius:50%;background:conic-gradient(transparent 70%,rgba(190,255,212,.85));-webkit-mask:radial-gradient(farthest-side,transparent 89%,#000 90%);mask:radial-gradient(farthest-side,transparent 89%,#000 90%);animation:turn 1.4s linear infinite}.ov.load .spin{display:block}' +
    '.ov:not(.load) .val,.ov:not(.load) .pc,.ov:not(.play) .tri,.ov:not(.err) .bang{display:none}' +
    '@container (max-width:47.9px) or (max-height:47.9px){.pc{display:none}}' +
    '@container (min-width:150px) and (min-height:140px){.scr{--b:min(92px,46cqmin,100cqh - 84px)}.txt{display:block;position:absolute;left:12px;right:12px;max-width:none;--g:min(12px,3cqh);top:calc(50% + var(--b)/2 + var(--g));max-height:calc(50% - var(--b)/2 - var(--g) - 2px);text-align:center}.btn{width:var(--b);height:var(--b)}}' +
    '@container (min-width:200px) and (max-height:139.9px) and (min-height:36px){.scr{gap:12px;padding:0 10px}.txt{display:block}.btn{width:min(64px,80cqh);height:min(64px,80cqh)}}' +
    '.err .t{font-size:12px;white-space:normal;overflow-wrap:anywhere;font-weight:400;color:#ffc9c2}.err .txt{overflow:auto;-webkit-user-select:text;user-select:text;cursor:text}@media (prefers-reduced-motion:reduce){.spin{animation-duration:6s}.ov .scr,.btn{animation:none!important;transition:none}}';
  const SCREEN = '<div class="scr"><button class="btn" type="button"><svg viewBox="0 0 100 100" aria-hidden="true"><circle class="ring" cx="50" cy="50" r="47"/><circle class="val" cx="50" cy="50" r="47" pathLength="100" stroke-dasharray="100" stroke-dashoffset="100"/><path class="tri" d="M38 33.5v33a2.5 2.5 0 0 0 3.8 2.1l26-16.5a2.5 2.5 0 0 0 0-4.2l-26-16.5a2.5 2.5 0 0 0-3.8 2.1z"/><path class="bang" d="M45.5 28h9l-1.5 29h-6zM50 63a5 5 0 1 1 0 10a5 5 0 1 1 0-10z"/><text class="pc" x="50" y="59"></text></svg><i class="spin"></i></button><div class="txt"><div class="t"></div><div class="d"></div></div></div>';
  const mb = (n) => (n < 1e6 ? Math.max(1, Math.round(n / 1000)) + ' KB' : (n / 1e6).toFixed(n < 1e7 ? 1 : 0) + ' MB');
  // how far a download is: from 0 to 1 when its size is known, else a guess that slows down
  const part = (x) => (x.done ? 1 : x.total ? Math.min(1, x.n / x.total) : x.n / (x.n + 4e6));
  const amount = (x) => { const s = (performance.now() - x.t) / 1000; return x.n ? (x.total ? `${mb(x.n)} of ${mb(x.total)}` : mb(x.n)) + (s > .7 ? ` \u00b7 ${mb(x.n / s)}/s` : '') : ''; };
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
          this._ownSize(this._autoW && VW, this._autoH && VH); if (host || this.option('showLoading') === false) this._bare(true); }
        if (this._gone) { this._gone = false; this.play().catch(() => {}); }
        this._onWin = this._onWin || (() => this._fit()); addEventListener('resize', this._onWin);   // browser zoom / moving to another screen change devicePixelRatio and fire window resize
        this._fit(); }
      // taken out of the page: the movie stops, as in Flash, unless it was only moved; put back later, it starts again
      disconnectedCallback() { if (this._onWin) removeEventListener('resize', this._onWin); setTimeout(() => { if (!this.isConnected && this.instance) { this._gone = true; this.destroy(); } }, 0); }
      static get observedAttributes() { return ['width', 'height', 'src', 'data']; }
      attributeChangedCallback(k, was, v) {
        if (!this._init || was === v || v === null) return;
        if (k === 'width' || k === 'height') { const s = cssSize(v); if (s) { this.style[k] = s; if (k === 'height') this._ratioH = false; } } else if (this.original) this._reload(v);
      }
      // the <embed>'s and <object>'s own properties: a new address plays another movie
      get width() { return this.getAttribute('width') || this.style.width.replace(/px$/, '') || String((this._own || {}).width || ''); } set width(v) { this.setAttribute('width', v); }
      get height() { return this.getAttribute('height') || this.style.height.replace(/px$/, '') || String((this._own || {}).height || ''); } set height(v) { this.setAttribute('height', v); }
      get src() { return this.getAttribute('src') || this.swfUrl || ''; } set src(v) { this.setAttribute('src', v); }
      get data() { return this.getAttribute('data') || this.swfUrl || ''; } set data(v) { this.setAttribute('data', v); }
      get movie() { return this.swfUrl || ''; } set movie(v) { this._reload(v); } get Movie() { return this.movie; } set Movie(v) { this._reload(v); }
      async _reload(url, opts) {
        const turn = this._turn = (this._turn || 0) + 1; if (this._loading) await this._loading.catch(() => {}); if (turn !== this._turn) return;
        if (this.instance) this.destroy(); this.params = { ...this._given }; this.swfBase = this.params.base && this.swfBase; this._set('idle'); return this._open(typeof url === 'string' ? new URL(url, document.baseURI).href : url, opts).catch((e) => { if (cfg().verbose) console.error('[reflashed]', e); });
      }
      // The size when the page gives none. It is a :host rule, not the element's own style, so whatever the page sets, now or later, wins:
      // pages add the player, call load() and give it a size after that (Newgrounds).
      _ownSize(w, h) {
        const o = this._own = { width: w || (this._own || {}).width || 0, height: h || (this._own || {}).height || 0 }, css = `:host{${o.width ? `width:${o.width}px;` : ''}${o.height ? `height:${o.height}px;` : ''}${this._isBare || this._clear ? 'background:none' : ''}}`, sr = this.shadowRoot;
        if (!this._ownCss) { try { this._ownCss = new CSSStyleSheet(); sr.adoptedStyleSheets = [...sr.adoptedStyleSheets, this._ownCss]; } catch (_) { this._ownCss = null; } if (!this._ownCss) sr.prepend(this._ownCss = document.createElement('style')); }
        if (this._ownCss.replaceSync) this._ownCss.replaceSync(css); else this._ownCss.textContent = css;
      }
      // nothing to see but the page (and the colour it gives the player): until the first frame, without the loading screen
      _bare(on) { if (!!this._isBare === on) return; this._isBare = on; this.shadowRoot.querySelector('.stage').style.opacity = on ? 0 : ''; this._ownSize(); }
      _isOwn(k) { return !this.style[k] && Math.abs(parseFloat(getComputedStyle(this)[k]) - this._own[k]) < .5; }
      // SWF size known (header): auto-sized axes follow the SWF; a lone auto height keeps the SWF aspect under the given width
      _setSwfSize(sz) { this.swfSize = sz; if (!sz) return; this.dispatchEvent(new CustomEvent('loadedmetadata', { detail: sz })); this.dispatchEvent(new CustomEvent('loadeddata')); const w = this._autoW && this._isOwn('width'), h = this._autoH && this._isOwn('height'); this._autoW = this._autoH = false; if (w || h) this._ownSize(w && sz.w, h && w && sz.h); this._ratioH = h && !w; this._fit(); }
      // current view in CSS px + device scale: the canvas fills the element; Flash does the scaling (scale/salign params) inside the view
      _view() { const w = this.clientWidth; let h = this.clientHeight; if (!w) return null; const r = this.swfSize ? this.swfSize.h / this.swfSize.w : VH / VW;
        if (this._ratioH) { this._ownSize(0, Math.max(1, Math.round(w * r))); h = this.clientHeight; }
        if (h < 8) { h = Math.max(1, Math.round(w * r)); if (this.style.height !== h + 'px') this.style.height = h + 'px'; }   // height:% inside an auto-height parent, or no height given with a width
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
      // the screen over the movie: 'play' (the button), 'load' (the ring, frac from 0 to 1) or 'err'; null: none
      _overlay(mode, title = '', detail = '', frac = 0) {
        const ov = this.ov; cancelAnimationFrame(this._out);
        if (!mode) { if (ov.hidden && !this._isBare) return; ov.classList.add('out');   // no fade: a movie's first frame can block the page for a second, and a fade begun before it shows the screen a second time after it
          const gone = () => { const p = this.instance && this.instance.player; if (p && p.running && !p.frames) this._out = requestAnimationFrame(gone); else { ov.hidden = true; this._bare(false); } }; gone(); return; }
        this._bare(false);
        if (!ov.firstChild) ov.innerHTML = SCREEN; const $ = (q) => ov.querySelector(q), b = $('.btn'), label = mode === 'play' ? 'Click to play' : title + (detail ? ' (' + detail + ')' : '');
        if (!ov.classList.contains(mode) || ov.classList.contains('out')) ov.className = 'ov ' + mode + (mode === 'load' && ov.hidden ? ' first' : ''); ov.hidden = false;
        $('.t').textContent = title; $('.d').textContent = detail; b.disabled = mode !== 'play'; if (b.title !== label) { b.title = label; b.setAttribute('aria-label', label); }
        if (mode === 'load') { const n = Math.round(frac * 100); $('.pc').textContent = n + '%'; $('.val').style.strokeDashoffset = 100 - n; }
      }
      // where the start is, by what has come in: 30% the movie, 55% the player (once a page), the rest its start. Also as an event, for pages that draw their own
      _progress(stage) {
        const L = this._load; if (!L || this.state === 'ready') return; if (stage) L.stage = stage; const m = L.movie, w = wasm;
        let title, x = null; const n = this._title || 'the movie';
        if (L.stage === 'wait') title = 'Waiting for another movie'; else if (L.stage === 'start') title = 'Starting ' + n;
        else if (!m.done) { title = 'Downloading ' + n; x = m; } else if (!w.done && w.n && part(w) < 1) { title = 'Downloading the player'; x = w; } else title = 'Preparing the player';
        const f = L.stage === 'start' ? .9 : .3 * part(m) + .55 * part(w); L.f = Math.max(L.f, f);
        this.dispatchEvent(new CustomEvent('reflashed-progress', { detail: { fraction: L.f, message: title, loaded: x ? x.n : 0, total: x ? x.total : 0 } }));
        if (this.option('showLoading') === false) { cancelAnimationFrame(this._out); this.ov.hidden = true; this._bare(true); } else this._overlay('load', title, x ? amount(x) : '', L.f);
      }
      _error(e) { const m = (e && e.message) || String(e); this._set('error', m); this._load = null; this._overlay('err', 'Flash content failed to load: ' + m); if (cfg().verbose) console.error('[reflashed]', e); }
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
      load(src, opts) { return this._open(src, opts); }
      _open(src, opts) { const p = this._load0(src, opts); this._loading = Promise.race([p, new Promise((ok) => { const on = () => { if (this.state === 'ready') { this.removeEventListener('reflashed-state', on); ok(); } }; this.addEventListener('reflashed-state', on); p.then(on, on); })]); this._loading.catch(() => {}); return p; }
      async _load0(src, opts = {}) {
        if (this.state === 'running' || this.state === 'starting') throw new Error('player already running (destroy() first)');
        this._given = this._given || { ...this.params };
        for (const k of PNAMES) if (!(k in this.params) && k !== 'align' && this.hasAttribute(k)) this.params[k] = this.getAttribute(k);   // <reflashed-player allowscriptaccess=... flashvars=...>, as on <embed>
        if (host) await host.ready;   // the visitor's settings
        if (opts.config) this.config = Object.assign({}, this.config, opts.config);
        for (const k of PNAMES) for (const c of [this.config, cfg()]) for (const n of Object.keys(c)) if (n.toLowerCase() === k && k !== 'align' && c[n] !== null && c[n] !== undefined && (c === this.config || !(k in this.params))) this.params[k] = c[n];
        Object.assign(this.params, opts.params || {}); if (this.params.flashvars && typeof this.params.flashvars === 'object') this.params.flashvars = new URLSearchParams(this.params.flashvars).toString(); if (opts.swfBase) this.swfBase = opts.swfBase; this._fit();
        if (host && !(src && src.bytes) && await host.frame(this, new URL(src, location.href).href)) return this;
        try {
          this._set('loading', 'runtime'); this.backend = 'air'; const mov = { n: 0, total: 0, t: performance.now(), done: false }; this._load = { f: 0, movie: mov, stage: '' }; this._title = src && src.bytes ? src.name || '' : '';
          const ap = this.option('autoplay'), auto = () => ap === 'on' || ap === true || (ap === 'auto' && (canAutoplay() || unclickable(this))); if (auto()) airModule().catch(() => {});   // comes in beside the movie
          const rt = runtime(); rt.catch(() => {});
          let bytes, name; if (src && src.bytes) { bytes = src.bytes; name = src.name || 'movie.swf'; this.swfUrl = src.url ? new URL(src.url, location.href).href : null; } else {
            const u = new URL(src, location.href); this.swfUrl = u.href; name = (u.pathname.split('/').pop() || 'movie.swf').replace(/[^\w.\-]/g, '_'); if (!/\.swf$/i.test(name)) name += '.swf';
            if (u.search && !/(^|&)flashvars=/.test(u.search.slice(1))) { const q = u.search.slice(1); this.params.flashvars = this.params.flashvars ? this.params.flashvars + '&' + q : q; }   // Flash sees URL query vars in loaderInfo.parameters
            try { this._title = decodeURIComponent(u.pathname.split('/').pop()) || name; } catch (_) { this._title = name; } this._set('loading', 'swf'); this._progress(); const r = await this._fetch(this._rewrite(u.href)); if (!r.ok) throw new Error(u.pathname + ': HTTP ' + r.status);
            if (host && host.hooked() && /^https?:/.test(r.url) && r.url.replace(/^\w+:/, '') !== this._rewrite(u.href).replace(/^\w+:/, '')) this.swfUrl = r.url;   // a page that serves its files itself says where they are from
            const total = +r.headers.get('content-length') || 0, rd = r.body.getReader(), z = r.headers.get('content-encoding'); let n = 0, last = 0, b = new Uint8Array(!z && total || 65536); if (!z) mov.total = total;   // read into one array: two copies of a big movie are a lot
            for (;;) { const { done, value } = await rd.read(); if (done) break; if (n + value.length > b.length) { const g = new Uint8Array(Math.max(2 * b.length, n + value.length)); g.set(b.subarray(0, n)); b = g; } b.set(value, n); n += value.length; mov.n = n; const t = performance.now(); if (t - last > 80) { last = t; this._progress(); } }
            bytes = n === b.length ? b : b.slice(0, n); }
          mov.done = true; mov.n = bytes.length; this._progress(); this._again = !(src && src.bytes) && !host && typeof this.option('fetch') !== 'function' && /^https?:/.test(this.swfUrl) ? this._rewrite(this.swfUrl) : null;
          try { await sizeLib(); this._setSwfSize(await window.SwfSize.parse(bytes)); } catch (_) { /* keep the placeholder size */ }
          if (!this.swfBase) this.swfBase = this.params.base ? new URL(this.params.base, this.swfUrl || location.href).href.replace(/\/?$/, '/') : (this.swfUrl || location.href);
          await rt; this._bytes = bytes; this._name = name;
          if (!auto()) { this._set('ready', 'click to play'); const m = this.metadata; this._overlay('play', this._title || name, ['Click to play', mb(bytes.length), m && `${m.w} \u00d7 ${m.h}`].filter(Boolean).join(' \u00b7 '));
            await new Promise((ok) => { this.ov.addEventListener('click', ok, { once: true }); this._playResolve = ok; }); }
          return await this.play();
        } catch (e) { this._error(e); throw e; }
      }
      async play() {
        if (this.state === 'running') return this; if (this.state === 'starting') return this._starting; if (!this._bytes && !this._again) throw new Error('nothing loaded');
        this._set('starting'); if (!this._load) this._load = { f: 0, movie: { n: 0, total: 0, t: 0, done: true }, stage: '' }; this._progress(starting ? 'wait' : 'player');
        return (this._loading = this._starting = serial(async () => { try { this._progress('player'); await this._start(); this._load = null; this._overlay(null); this._set('running', this._name); if (this._init && !this.isConnected) this.disconnectedCallback(); return this; } catch (e) { this._error(e); throw e; } }));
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
        o.onFSCommand = (n, a) => { const id = this.id || this.getAttribute('name'); for (const f of [this.onFSCommand, ...(this._fs || []), id && window[id + '_DoFSCommand']]) if (typeof f === 'function') f.call(this, n, a); };
        if (typeof open === 'function') o.openURL = open; else if (open === 'deny') o.openURL = () => {}; else if (open === 'confirm') o.confirmURL = true;
        const gs = host ? host.settings : this.option('globalSettings'); if (typeof gs === 'function') o.globalSettings = gs;
        for (const k of ['socketProxy', 'fonts', 'pageUrl', 'frameRate', 'playerVersion', 'scriptSeconds', 'wheel', 'gamepad']) if (this.option(k)) o[k] = this.option(k);
        if (o.scriptSeconds && !o.scriptStuck) { let n = 0, at = 0; o.scriptStuck = () => { const t = performance.now(); n = t - at < 17e3 ? n + 15 : 15; at = t; return n >= o.scriptSeconds; }; }   // asked every 15 seconds
        if (this.option('letterbox') === 'on') o.onFrame = () => this._bars();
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
          const fv = params.flashvars || '', [mod, sigs] = await Promise.all([airModule(), airSigs()]); this._progress('start');
          const player = await window.AIRPlayer.start(c, { swf: bytes, swfAgain: this._again, swfUrl: this.swfUrl || this.swfBase || location.href, name, wasm: mod, sigs, assets: AS(''),
            size: () => { const v = this._lastView || view; return [v.w, v.h]; }, dpr: view.dpr, flashVars: fv, allowScriptAccess: params.allowscriptaccess, allowNetworking: params.allownetworking, allowFullScreen: params.allowfullscreen, allowFullScreenInteractive: params.allowfullscreeninteractive, fullscreenElement: this, quality: params.quality ? String(params.quality).toLowerCase() : undefined,
            ...this._options(), params: { scale: params.scale, salign: params.salign, bgcolor: params.bgcolor, menu: params.menu, wmode: params.wmode, base: params.base, play: params.play, loop: params.loop, forceScale: this.option('forceScale') === true, forceAlign: this.option('forceAlign') === true }, baseUrl: this.option('baseUrl') || document.baseURI, volume: this.volume,
            jit: !(this.option('jit') === false || Q.get('jit') === '0'), hwVideo: Q.get('hwvideo') === '0' ? false : Q.get('hwvideo') || this.option('hwVideo'), test: Q.has('test'), asTrace: !!this.option('trace') || !!this._tracer || Q.has('astrace'), keys: c, eiTarget: this, objectId: this.id || this.getAttribute('name') || '',
            log: (s) => this._log(s), verbose: cfg().verbose, onError: (e) => this._error(e) });
          if (this._again && bytes.length > 1 << 20) this._bytes = null;   // the player lets go of a big movie once it has read it
          this.instance = { backend: 'air', player, canvas: c }; this._fit(); }
      }
      // RGBA at backbuffer pixel (x, y) from the top-left, default the centre (tests)
      async probe(x, y) { const i = this.instance; if (!i) return null;
        const g = i.player.gl, cv = i.player.canvas, a = new Uint8Array(4); if (x === undefined) x = cv.width >> 1; if (y === undefined) y = cv.height >> 1; g.bindFramebuffer(g.READ_FRAMEBUFFER, null); g.readPixels(x, cv.height - 1 - y, 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); return Array.from(a); }
      // letterbox 'on': black over what lies outside the stage. As Ruffle, only while the movie is shown whole and in the middle: one that sets another scale mode or alignment fills the page's room itself
      _bars() {
        const i = this.instance, v = this._lastView, m = this.swfSize, x = i && i.player.exports; let w = 0, h = 0;
        if (x && v && m && !(x.air_page_scale() & 255) && !/^transparent$/i.test(this.params.wmode || '')) { const k = Math.min(v.w / m.w, v.h / m.h); w = Math.max(0, (v.w - m.w * k) / 2); h = Math.max(0, (v.h - m.h * k) / 2); }
        const key = w.toFixed(2) + ' ' + h.toFixed(2); if (key === this._barsAt) return; this._barsAt = key; const s = this.shadowRoot.querySelector('.stage'); for (const b of s.querySelectorAll('.bar')) b.remove();
        for (const side of w > .5 ? ['left', 'right'] : h > .5 ? ['top', 'bottom'] : []) { const b = document.createElement('div'); b.className = 'bar'; b.style.cssText = `position:absolute;background:#000;pointer-events:none;${w > .5 ? `top:0;bottom:0;width:${w}px` : `left:0;right:0;height:${h}px`};${side}:0`; s.append(b); }
      }
      destroy() { const i = this.instance; this.instance = null; if (this._barsAt) this._bars(); const st = this.shadowRoot && this.shadowRoot.getElementById('flash-settings-host'); if (st) st.remove(); if (i) { try { i.player.stop(); } catch (_) {} } this._set('idle'); this._overlay(null); }
    }
    customElements.define(TAG, ReflashedPlayer); if (host) host.define(ReflashedPlayer);
  }
  define();   // <reflashed-player> in markup works without any object/embed on the page
  RF.createPlayer = (config) => { define(); const p = document.createElement(TAG); if (config) p.config = config; return p; };

  // ---- finding Flash content
  const low = (s) => (s || '').trim().toLowerCase(), swfUrl = (u) => !!u && /\.(?:swf|spl)(?:$|[?#])/i.test(u.trim());
  const PNAMES = ['flashvars', 'bgcolor', 'allowscriptaccess', 'base', 'scale', 'salign', 'wmode', 'quality', 'menu', 'allowfullscreen', 'allowfullscreeninteractive', 'allownetworking', 'align', 'play', 'loop'];
  const kids = (el, sel) => [...el.children].filter((c) => c.matches(sel));
  function paramMap(el) { const m = {}; if (el.localName === 'embed') { for (const n of PNAMES.concat(['movie', 'src'])) if (el.hasAttribute(n)) m[n] = el.getAttribute(n); } else for (const p of kids(el, 'param')) { const n = low(p.getAttribute('name')); if (n && !(n in m)) m[n] = p.getAttribute('value') || ''; } return m; }
  const objUrl = (el) => { const m = paramMap(el); return el.localName === 'embed' ? el.getAttribute('src') : (m.movie || m.src || el.getAttribute('data') || null); };
  const TYPES = [MIME, 'application/futuresplash', 'application/x-shockwave-flash2-preview', 'application/vnd.adobe.flash.movie'];
  // YouTube's old Flash embeds: browsers turn those into YouTube's own player themselves, over https:
  const youtube = (u) => { try { const a = new URL(u, document.baseURI); return a.pathname.startsWith('/v/') && /^(?:(?:www\.|m\.)?youtube(?:-nocookie)?\.com|youtu\.be)$/i.test(a.hostname) && a; } catch (_) { return false; } };
  function tube(el) { const u = objUrl(el), a = youtube(u); if (!a) return false; if (a.protocol === 'http:' && location.protocol === 'https:') a.protocol = 'https:'; const k = el.localName === 'embed' ? 'src' : 'data'; if (el.getAttribute(k) !== a.href && (a.href !== u || k === 'data')) el.setAttribute(k, a.href); return true; }
  function isFlash(el) { const t = low(el.getAttribute('type')); if (tube(el) || el.closest('video,audio')) return false; if (TYPES.includes(t)) return true; if (el.localName === 'embed') return swfUrl(el.getAttribute('src')); if (low(el.getAttribute('classid')) === CLSID) return true; return swfUrl(objUrl(el)); }
  const nested = (el) => [...el.querySelectorAll('object,embed')];
  function describe(el) {   // merge the element with nested flash objects/embeds (SWFObject: object > object, object > embed)
    const all = [el, ...nested(el).filter(isFlash)], P = {}; let url = null, w = null, h = null;
    for (const e of all) { const u = objUrl(e); if (!url && u) url = u; const m = paramMap(e); for (const k in m) if (!(k in P)) P[k] = m[k]; if (!w && e.getAttribute('width')) w = e.getAttribute('width'); if (!h && e.getAttribute('height')) h = e.getAttribute('height'); }
    return { url, P, w, h };
  }
  const cssSize = (v) => (v == null || v === '' ? null : /^\d+(\.\d+)?$/.test(v.trim()) ? v.trim() + 'px' : /^\d+(\.\d+)?(%|px|em|rem|vw|vh)$/.test(v.trim()) ? v.trim() : null);
  function replace(el) {
    const d = describe(el); if (!d.url) return null; define(); const tag = host ? host.tag(el.localName) : TAG, pl = document.createElement(tag), r = el.getBoundingClientRect();
    if (tag !== TAG) for (const a of el.attributes) if (!/^on/i.test(a.name)) pl.setAttribute(a.name, a.value);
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
    let t = 0; const later = () => { clearTimeout(t); t = setTimeout(() => scan(), 10); };
    const go = () => { scan(); new MutationObserver((ms) => { for (const m of ms) for (const n of m.addedNodes) if (n.nodeType === 1 && (/^(object|embed)$/.test(n.localName) || n.querySelector('object,embed'))) { later(); return; } }).observe(document.documentElement, { childList: true, subtree: true }); };
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', go, { once: true }); else go();
  }
  RF.polyfill = () => { RF.deactivated = null; scan(); };
})();
