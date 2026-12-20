// Browser host for the PPAPI (Pepper) Flash Player: PPP_* sequence + Stage3D via PPB_Graphics3D/PPB_OpenGLES2 -> WebGL (web/gles2.js).
// usage: const p = new PepperPlayer(canvas, {base:'assets/', elfName:'pp.elf', jsonName:'pp.json'}); await p.load(); await p.startPP(bytes, 'movie.swf');
const NET_FORBIDDEN = /^(accept-charset|accept-encoding|access-control-.*|connection|content-length|cookie2?|date|dnt|expect|host|keep-alive|origin|referer|set-cookie|te|trailer|transfer-encoding|upgrade|via|user-agent|proxy-.*|sec-.*)$/i;   // forbidden request header names (fetch spec)
class PepperPlayer extends FlashPlayer {
  envOverrides() {
    const spin = (() => { const mc = new MessageChannel(), q = []; mc.port1.onmessage = () => { const f = q.shift(); if (f) f(); }; return (f) => { q.push(f); mc.port2.postMessage(0); }; })(); // JSPI coroutine threads (same as host/run.js): host_block suspends the calling wasm stack
    const self = this; this.waiters = new Map();
    return {
      host_jit: new WebAssembly.Suspending((t) => self.jit ? self.jit.translate(t) : 0),   // NanoJIT->wasm (web/jit.js); only with ?jit=1
      host_jit_prot: (b, l, p) => self.jit ? self.jit.prot(b, l, p) : 0,
      host_block: new WebAssembly.Suspending((key, ms) => new Promise((res) => { let t, w = null; const fin = (v) => { if (w === null) return; w = null; clearTimeout(t); res(v); };
        const rec = { fin }; w = rec; if (key) { let l = self.waiters.get(key); if (!l) self.waiters.set(key, l = []); l.push(rec); }
        if (ms >= 0) { const due = performance.now() + ms, expire = () => { if (key) { const l = self.waiters.get(key); const i = l.indexOf(rec); if (i >= 0) l.splice(i, 1); } fin(110); };
          // precise timeout: setTimeout has 1-2 ms (and 4 ms when nested) jitter, which made the 60 fps frame timer run at 57 fps; sleep until 2.5 ms before the deadline, then poll through MessageChannel (no clamping)
          const arm = () => { if (w === null) return; const r = due - performance.now(); if (r <= 0) expire(); else if (r > 3.5) t = setTimeout(arm, r - 2.5); else spin(arm); }; arm(); } })),
      host_fetch: new WebAssembly.Suspending(async (urlp, outp) => { try { let u = self.cstr(urlp); const sw = self.swfBase ? new URL(self.swfBase, location.href) : new URL(new URLSearchParams(location.search).get('swf') || '', location.href); if (u.startsWith('http://localhost/')) u = new URL(u.slice(17), sw).href;
        const r = await fetch(u); if (!r.ok) return -r.status; const b = new Uint8Array(await r.arrayBuffer()); const p = self.EX.malloc(b.length + 1); self.u8().set(b, p); const d = self.dv(); d.setUint32(outp, p, true); d.setUint32(outp + 4, b.length, true); return b.length; } catch (e) { return -1; } }),
      // in-memory VFS persistence (ppb_shim.c PPB_Flash_File_ModuleLocal): localStorage 'ppvfs:<path>' = base64 data ('dir/' keys = directories)
      host_vfs: (op, a, b, c) => { try { if (op === 5) { const tx = new TextDecoder().decode(self.u8().slice(a, a + b)); if (self.onTrace) self.onTrace(tx); else self.log('[trace] ' + tx); return 0; } if (op === 6) { const j = new TextDecoder().decode(self.u8().slice(a, a + b)); self.flashMenuShow(JSON.parse(j), (c << 16) >> 16, c >> 16); return 0; }   // PPB_Flash_Menu Show (ppb_shim.c): json tree, location
        if (op === 7) { self.openUrl(self.cstr(a), b); return 0; }   // PPB_Flash Navigate (Global Settings, About ...)
        if (op >= 25 && op <= 27) return self.lcOp(op, a, b, c);   // LocalConnection bridge (ppb_shim.c, Sessions 50, 51)
        if (op >= 20 && op <= 24) return self.eiOp(op, a, b, c);   // ExternalInterface: ExecuteScript (ppb_shim.c, Session 49)
        if (op >= 10 && op <= 18) return self.netOp(op, a, b, c);   // URLRequest networking (ppb_shim.c, Session 45)
        const LS = globalThis.localStorage, P = 'ppvfs:';
        if (op === 0) { self.vfsKeys = []; for (let i = 0; i < LS.length; i++) { const k = LS.key(i); if (k.startsWith(P)) self.vfsKeys.push(k); } return self.vfsKeys.length; }
        if (op === 1) { const k = self.vfsKeys[a], v = atob(LS.getItem(k) || ''); const d = new Uint8Array(v.length); for (let i = 0; i < v.length; i++) d[i] = v.charCodeAt(i); self.vfsData = d;
          const p = new TextEncoder().encode(k.slice(P.length)); if (p.length + 1 > c) return -1; self.u8().set(p, b); self.u8()[b + p.length] = 0; return d.length; }
        if (op === 2) { self.u8().set(self.vfsData, b); return 0; }
        if (op === 3) { const d = self.u8().subarray(b, b + c); let s2 = ''; for (let i = 0; i < d.length; i += 8192) s2 += String.fromCharCode.apply(null, d.subarray(i, i + 8192)); { const k = P + self.cstr(a), v = btoa(s2); if (LS.getItem(k) !== v) LS.setItem(k, v); } return 0; }   // identical content (two tabs / players writing the same settings.sol, Session 52) is not rewritten: no storage event for the other tabs
        if (op === 4) { LS.removeItem(P + self.cstr(a)); return 0; }
      } catch (e) { } return -1; },
      host_wake: (key, n) => { const l = self.waiters.get(key); if (!l) return; const k = n < 0 ? l.length : Math.min(n, l.length); for (const r of l.splice(0, k)) r.fin(0); },
      host_spawn: (idx) => { self.promisingThread(idx).catch((e) => self.log('[thread ' + idx + '] failed: ' + e.message + '\n')); },
    };
  }
  hostGL(name, argp) {
    if (name === '#create') { // Graphics3D context: the canvas becomes a WebGL canvas
      const gl = this.canvas.getContext('webgl2', { alpha: false, antialias: false, preserveDrawingBuffer: true }) || this.canvas.getContext('webgl', { alpha: false, antialias: false, preserveDrawingBuffer: true });
      this.gl = gl; this.canvas.dataset.gl = gl ? (gl instanceof WebGL2RenderingContext ? 'webgl2' : 'webgl') : 'none';
      if (!this.sigsP) throw new Error('gles2 sigs not loaded');
      this.gles = makeGLES2(gl, () => this.memory.buffer, this.sigs, (n) => this.EX.malloc(n)); this.glCalls = 0; return 0;
    }
    if (name === '#resize') { const d = this.dv(); const w = d.getUint32(argp + 4, true), h = d.getUint32(argp + 8, true); this.canvas.width = w; this.canvas.height = h; this.gl && this.gl.viewport(0, 0, w, h); return 0; }
    if (name === '#swap') { if (!this.frames) this.mark('first_swap'); this.frames++; (this.swapT = this.swapT || []).push(performance.now()); this.canvas.dataset.frames = this.frames; return 0; }
    if (!this.gles) return 0;
    if (this.glErr === undefined) { this.glErr = /[?&]glerr/.test(location.search); this.glLogOn = this.glErr || /[?&]gllog/.test(location.search); }   // perf: the query was re-parsed and every call name kept (unbounded array) on each call
    this.glCalls++; if (this.glLogOn) (this.glLog = this.glLog || []).push(name); try { const r = this.gles.call(name, argp); if (this.glErr && name !== 'GetError') { const e = this.gl.getError(); if (e) { (this.glLog = this.glLog || []).push('!' + name + '=0x' + e.toString(16)); } } return r; } catch (e) { this.log('[gl] ' + name + ' failed: ' + e.message + '\n'); return 0; }
  }
  // PPAPI view: rect in CSS px, device scale = dpr. applyView() stores it and tells the C shim; setView() (live resize / zoom / DPR change) queues a DidChangeView that tick() delivers.
  applyView(v) { const dpr = v.dpr || (typeof devicePixelRatio === 'number' ? devicePixelRatio : 1); this.view = { w: Math.max(1, Math.round(v.w)), h: Math.max(1, Math.round(v.h)), dpr }; this.EX.rt_ppb_set_size(this.view.w, this.view.h, Math.round(dpr * 1000));
    const c = this.canvas; if (!this.gl) { c.width = Math.round(this.view.w * dpr); c.height = Math.round(this.view.h * dpr); }   // Flash resizes the buffer itself once it handles DidChangeView
    if (!this.fitCss && c.style) { c.style.width = this.view.w + 'px'; c.style.height = this.view.h + 'px'; } }
  setView(w, h, dpr) { const o = this.view; if (o && o.w === Math.round(w) && o.h === Math.round(h) && o.dpr === dpr) return; this.view = { w: Math.max(1, Math.round(w)), h: Math.max(1, Math.round(h)), dpr: dpr || o.dpr }; if (this.evq) this.evq.push({ view: this.view }); }
  async startPP(swfBytes, swfName = 'movie.swf') {
    if (this.fontsReady) await this.fontsReady;   // bundled Liberation fonts must be loaded before the first measureText
    this.sigs = await (await fetch(this.base + 'gles2_sigs.json')).json(); this.sigsP = true;
    const ex = this.EX, dv = () => this.dv(), J = this.J, TLS = 0x0e000000, ex_ = J.exports;
    // view size (Session 46): CSS px (= PPAPI DIP) from the host (this.view = {w,h,dpr}) or the SWF header; Flash renders w*dpr x h*dpr (PPB_View GetDeviceScale = dpr)
    if (!this.view) { const sz = typeof SwfSize !== 'undefined' ? await SwfSize.parse(swfBytes) : null; this.view = { w: sz ? sz.w : 320, h: sz ? sz.h : 240 }; }
    this.applyView(this.view); this.W = this.view.w; this.H = this.view.h; this.heap = 0x0c000000; this.vfs['/' + swfName] = swfBytes; this.dbgOpen = /[?&]dbgopen/.test(location.search); this.vfs['/etc/adobe/mms.cfg'] = new TextEncoder().encode(/[?&]jit=1/.test(location.search) ? 'AS3OSR=0\nAS3Inline=0\n' : 'AS3JIT=0\nAS3OSR=0\nAS3Inline=0\n'); this.vfs['/etc/adobe/mm.cfg'] = new TextEncoder().encode('ErrorReportingEnable=1\n');   // trace() capture: NOTES Session 15
    let sp = 0x0f000000 - 64; this.w('esp', sp); this.w('gs_base', TLS); this.w('fs_base', TLS); dv().setUint32(TLS, TLS, true); this.w('esp', sp - 0x1000);
    if (/[?&]jit=1/.test(location.search) && window.NJit && !/[?&]nojitx/.test(location.search)) { this.jit = new NJit(this); this.jit.reserve(); }
    if (ex.rt_libc_init) ex.rt_libc_init();
    const EXs = this.EX; EXs.rt_set_jspi(1); this.lcInit();
    const rhc = WebAssembly.promising(EXs.rt_host_call); this.promisingThread = WebAssembly.promising(EXs.rt_thread_main); this.rhc = rhc;
    const callx = async (addr, ...a) => (await rhc(0, addr, a.length, a[0] >>> 0, a[1] >>> 0, a[2] >>> 0, a[3] >>> 0)) >>> 0;
    const str = this.str.bind(this), alloc = this.alloc.bind(this);
    this.mark('startPP_begin'); await callx(J.init); for (const f of J.init_array) if (f && f !== 0xffffffff) await callx(f);
    if (/[?&]trace/.test(location.search) && ex.rt_ppb_trace) ex.rt_ppb_trace(1);
    if (/[?&]g2d=1/.test(location.search) && ex.rt_ppb_set_no3d) ex.rt_ppb_set_no3d(1);
    if (/[?&]hand=0/.test(location.search) && ex.rt_hand_set) ex.rt_hand_set(0);   // hand=0: lifted code instead of runtime/hand_raster.c (Session 57 side-by-side checks)   // g2d=1: no Graphics3D, Flash draws through Graphics2D (same path as the native host tools/native/pp)
    this.mark('libc_init_done'); await callx(ex_.PPP_InitializeModule, 0x1234, ex.rt_ppb_get_fn()); this.mark('initmodule_done');
    const ppp = await callx(ex_.PPP_GetInterface, str('PPP_Instance;1.1'));
    this.eiEnsure(); const PA = [['id', this.eiId], ['name', this.eiId], ['src', '/' + swfName], ['width', String(this.view.w)], ['height', String(this.view.h)], ['wmode', this.wmode === 'opaque' ? 'direct' : this.wmode]]; for (const [k, v] of Object.entries(this.params || {})) if (!PA.some((q) => q[0].toLowerCase() === k.toLowerCase())) PA.push([k, String(v)]);   // polyfill: flashvars, bgcolor, allowScriptAccess, base ... (this.params, web/flashwasm.js)
    const an = alloc(4 * PA.length), av = alloc(4 * PA.length); PA.forEach(([k, v], i) => { dv().setUint32(an + 4 * i, str(k), true); dv().setUint32(av + 4 * i, str(v), true); });
    this.pppInst = ppp; this.pppInput = await callx(ex_.PPP_GetInterface, str('PPP_InputEvent;0.1'));
    const ld = ex.rt_ppb_doc_loader(str('/' + swfName));
    await callx(dv().getUint32(ppp, true), 1, PA.length, an, av);
    await callx(dv().getUint32(ppp + 8, true), 1, ex.rt_ppb_view()); await callx(dv().getUint32(ppp + 12, true), 1, 1);
    await callx(dv().getUint32(ppp + 16, true), 1, ld);
    this.mark('didcreate_done'); this.running = true; this.tick(); this.eiCands(swfBytes).catch((e) => this.log('[ExternalInterface] candidates failed: ' + e.message + '\n'));
  }
  // PPP_InputEvent: DOM events -> PP_InputEvent resources (rt_ppb_input_new) -> HandleInputEvent, serialised with the pump in tick()
  attach() {
    const c = this.canvas; this.evq = []; c.tabIndex = 0;
    const mods = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0) | (e.buttons & 1 ? 64 : 0) | (e.buttons & 4 ? 128 : 0) | (e.buttons & 2 ? 256 : 0);
    const pos = (e) => { const r = c.getBoundingClientRect(); const v = this.view; return [Math.floor((e.clientX - r.left) * v.w / r.width), Math.floor((e.clientY - r.top) * v.h / r.height)]; };   // plugin coordinates = view DIP (CSS px), not backbuffer pixels (DPR)
    const btn = (e) => [0, 1, 2][e.button] ?? 0;
    const mouse = (type) => (e) => { const [x, y] = pos(e); this.evq.push([type, mods(e), btn(e), x, y, type <= 1 ? (e.detail || 1) : 0, 0, null]); e.preventDefault(); };
    // Drag capture: pointer capture on pointerdown routes the following mousemove/mouseup to the canvas even outside it (Chrome and Firefox);
    // pos() is unclamped so Flash sees coordinates outside the stage. A window-level mouseup/blur fallback releases a stuck button.
    this.heldBtn = 0;
    c.addEventListener('pointerdown', (e) => { if (e.pointerType === 'mouse') { this.heldBtn |= 1 << e.button; try { c.setPointerCapture(e.pointerId); } catch (_) {} } });
    const rel = (e) => { if (e.pointerType === 'mouse') { this.heldBtn &= ~(1 << e.button); try { c.releasePointerCapture(e.pointerId); } catch (_) {} } };
    c.addEventListener('pointerup', rel); c.addEventListener('pointercancel', rel);
    window.addEventListener('mouseup', (e) => { if (e.composedPath()[0] !== c && this.heldBtn & (1 << e.button)) { this.heldBtn &= ~(1 << e.button); mouse(1)(e); } }, true);   // fallback when capture was refused
    c.addEventListener('mousedown', (e) => { c.focus(); mouse(0)(e); }); c.addEventListener('mouseup', (e) => { this.heldBtn &= ~(1 << e.button); mouse(1)(e); }); c.addEventListener('mousemove', mouse(2));
    c.addEventListener('mouseenter', mouse(3)); c.addEventListener('mouseleave', mouse(4));
    c.addEventListener('contextmenu', (e) => { e.preventDefault(); e.stopPropagation(); const [x, y] = pos(e); { const q = new URLSearchParams(location.search), g = (k, d) => q.has(k) ? +q.get(k) : d; setTimeout(() => this.evq.push([g('ctxtype', 10), g('ctxmods', mods(e)), g('ctxbtn', 2), x, y, g('ctxclk', 1), 0, null]), g('ctxdelay', 0)); } this.menuAsked(e.clientX, e.clientY); });   // PP_INPUTEVENT_TYPE_CONTEXTMENU (10): Flash answers with PPB_Flash_Menu Create+Show
    this.hookCursor((css) => { if (c.style.cursor !== css) c.style.cursor = css; });
    c.addEventListener('wheel', (e) => { const [x, y] = pos(e), k = e.deltaMode === 1 ? 40 : e.deltaMode === 2 ? 400 : 1, sc = (v) => Math.round(-v * k * 1.2);   // PPAPI wheel delta: up positive, 120 per tick
      this.evq.push([5, mods(e), 0, sc(e.deltaX), sc(e.deltaY), e.deltaMode === 2 ? 1 : 0, 0, null]); e.preventDefault(); }, { passive: false });
    const key = (e) => { if (e.type === 'keyup') { this.evq.push([8, mods(e), 0, 0, 0, 0, e.keyCode, null]); return; }
      this.evq.push([6, mods(e) | (e.repeat ? 32 : 0), 0, 0, 0, 0, e.keyCode, null]);   // RAWKEYDOWN
      if (e.key.length === 1) this.evq.push([9, mods(e), 0, 0, 0, 0, e.key.charCodeAt(0), e.key]);   // CHAR
      else if (e.key === 'Enter') this.evq.push([9, mods(e), 0, 0, 0, 0, 13, '\r']);
      e.preventDefault(); };
    c.addEventListener('keydown', key); c.addEventListener('keyup', key);
    c.addEventListener('focus', () => this.evq.push('focus1')); c.addEventListener('blur', () => this.evq.push('focus0'));
  }
  // Cursors: PPB_CursorControl(Dev);0.4 SetCursor / PPB_MouseCursor;1.0 SetCursor are not implemented in the C shim; their unhandled-call log line carries (instance, type, custom image) which we turn into a CSS cursor name passed to apply(css).
  // Shared by the JSPI host (apply sets canvas.style.cursor) and the threads worker (apply posts it to the page).
  hookCursor(apply) {
    const CUR = ['default', 'crosshair', 'pointer', 'text', 'wait', 'help', 'e-resize', 'n-resize', 'ne-resize', 'nw-resize', 's-resize', 'se-resize', 'sw-resize', 'w-resize', 'ns-resize', 'ew-resize', 'nesw-resize', 'nwse-resize', 'col-resize', 'row-resize', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'move', 'vertical-text', 'cell', 'context-menu', 'alias', 'progress', 'no-drop', 'copy', 'none', 'not-allowed', 'zoom-in', 'zoom-out', 'grab', 'grabbing'];
    const ol = this.log; this.cursorLog = 0; let cur = '';
    this.log = (s) => { const m = /PPB_(?:CursorControl\(Dev\);0\.4|MouseCursor;1\.0)\[\d\] SetCursor a0=\w+ a1=(\w+) a2=(\w+)/.exec(s);
      if (m) { const t = m[1] | 0, css = t === -1 ? 'default' : (CUR[t] || 'default'); this.cursorLog++; if (cur !== css) { cur = css; apply(css); ol.call(this, 'cursor type ' + t + ' -> ' + css + '\n'); } this.lastCursorType = t; return; }   // custom image (type -1) needs the C shim to read the image resource: falls back to the arrow
      return ol.call(this, s); };
  }
  // Right-click menu (Windows 7 look, web/ctxmenu.js). Flash's own menu (PPB_Flash_Menu) is shown instead when the C shim forwards it (this.flashMenu), else the default host menu.
  async contextMenu(x, y) { return window.FlashContextMenu && window.FlashContextMenu.showDefault(this, x, y, this.canvas); }
  // Flash's own menu: PPB_Flash_Menu Show -> flashMenuShow(tree, x, y) (plugin coordinates); the pick/cancel goes back through rt_ppb_menu_done. Real Flash shows no menu when the SWF handles the right mouse button (hover.swf): nothing is shown then. player.defaultMenu=true restores the old host menu after 1.5 s without a Flash Show.
  menuAsked(cx, cy) { this.menuPos = [cx, cy]; clearTimeout(this.menuT); this.flashShown = false; if (this.defaultMenu) this.menuT = setTimeout(() => { if (!this.flashShown) this.contextMenu(cx, cy); }, 1500); }
  flashMenuShow(tree, x, y) {
    this.flashShown = true; clearTimeout(this.menuT); const c = this.canvas, r = c.getBoundingClientRect(); const cx = this.menuPos ? this.menuPos[0] : r.left + x * r.width / this.view.w, cy = this.menuPos ? this.menuPos[1] : r.top + y * r.height / this.view.h;
    const FM = window.FlashContextMenu, done = (ok, id) => { this.menuPos = null; this.EX.rt_ppb_menu_done(ok, id); };
    if (!FM) return done(0, 0); FM.showFlash(tree, cx, cy, c).then((it) => done(it ? 1 : 0, it ? it.id : 0));
  }
  // ---- URLRequest networking (Session 45): ppb_shim.c asks through host_vfs ops 10..18; all synchronous (no JSPI), completion is polled by net_poll() from the PPAPI pump.
  // 10 start(id, req*) 11 poll-headers(id) 12/13 string len/copy(id, which 0 url 1 redirect url 2 redirect method 3 status line 4 headers) 14 read(id, buf, n) 15 progress(id, int32[4]) 16 close(id) 17 navigate(req*) 18 status(id)
  netCreds() { return !!this.netCredentials || new URLSearchParams(location.search).get('creds') === '1'; }   // Flash never sets ALLOWCREDENTIALS: opt in to cookies on cross-origin requests with &creds=1 or player.netCredentials = true (needs Access-Control-Allow-Credentials on the server)
  mapUrl(u) { if (u.startsWith('http://localhost/')) { const sw = this.swfBase ? new URL(this.swfBase, location.href) : new URL(new URLSearchParams(location.search).get('swf') || '', location.href); return new URL(u.slice(17), sw).href; } return u; }
  netReq(sp) { const d = this.dv(), g = (i) => d.getUint32(sp + 4 * i, true), s = (i) => (g(i) ? this.cstr(g(i)) : ''), headers = [];
    for (const l of s(2).split(/\r?\n/)) { const k = l.indexOf(':'); if (k <= 0) continue; const n = l.slice(0, k).trim(), v = l.slice(k + 1).trim(); if (n && !NET_FORBIDDEN.test(n)) headers.push([n, v]); }   // browser-controlled headers are dropped (fetch would ignore them or fail)
    const bl = g(4); return { url: s(0), method: (s(1) || 'GET').toUpperCase(), headers, body: bl ? this.u8().slice(g(3), g(3) + bl) : null, cred: g(5), follow: g(6), recup: g(7), recdn: g(8), target: g(9) ? s(9) : '' }; }
  netStart(id, sp) {
    const q = this.netReq(sp), n = { id, head: null, err: false, q: [], qb: 0, done: false, recv: 0, total: -1, sent: q.body ? q.body.length : 0, tot: q.body ? q.body.length : 0, ac: new AbortController() };
    this.nets.get(id)?.ac.abort(); this.nets.set(id, n);
    const url = this.mapUrl(q.url), init = { method: q.method, headers: q.headers, credentials: q.cred || this.netCreds() ? 'include' : 'same-origin', redirect: 'follow', signal: n.ac.signal };
    if (q.body && q.method !== 'GET' && q.method !== 'HEAD') init.body = q.body;
    (async () => { try { const r = await fetch(url, init), h = []; r.headers.forEach((v, k) => h.push(k + ': ' + v)); const cl = r.headers.get('content-length');
        n.total = cl && !r.headers.get('content-encoding') ? +cl : -1; n.head = { status: r.status, text: r.statusText, url: r.url === url ? q.url : r.url, headers: h.length ? h.join('\n') + '\n' : '' };
        if (!r.body) { const b = new Uint8Array(await r.arrayBuffer()); n.q.push(b); n.qb += b.length; n.recv += b.length; }
        else { const rd = r.body.getReader(); for (;;) { const { done, value } = await rd.read(); if (done) break; n.q.push(value); n.qb += value.length; n.recv += value.length; if (n.qb > 8e6) await new Promise((res) => { n.drain = res; }); } }   // pause the download while Flash has not read 8 MB
        n.done = true; } catch (e) { n.err = true; n.done = true; if (!n.head) this.log('[net] ' + q.method + ' ' + url + ' failed: ' + e.message + '\n'); } })();
    return 0; }
  netOp(op, a, b, c) { this.nets = this.nets || new Map(); const n = this.nets.get(a), d = this.dv();
    switch (op) {
      case 10: return this.netStart(a, b);
      case 11: return !n ? -1 : n.head ? 1 : n.err ? -1 : 0;
      case 12: case 13: { if (!n || !n.head) return 0; if (op === 12) { const h = n.head; const t = [h.url, '', '', 'HTTP/1.1 ' + h.status + (h.text ? ' ' + h.text : ''), h.headers][b] || ''; n.sb = new TextEncoder().encode(t); return n.sb.length; } this.u8().set(n.sb, c); return n.sb.length; }
      case 14: { if (!n) return -1; if (n.qb > 0) { let w = 0; const m = this.u8(); while (w < c && n.q.length) { const ch = n.q[0], k = Math.min(ch.length, c - w); m.set(ch.subarray(0, k), b + w); w += k; if (k === ch.length) n.q.shift(); else n.q[0] = ch.subarray(k); } n.qb -= w; if (n.drain && n.qb < 4e6) { n.drain(); n.drain = null; } return w; } return n.err ? -1 : n.done ? -3 : 0; }
      case 15: { if (!n) return 0; d.setInt32(b, n.recv, true); d.setInt32(b + 4, n.total, true); d.setInt32(b + 8, n.head ? n.sent : 0, true); d.setInt32(b + 12, n.tot, true); return 1; }
      case 16: if (n) { n.ac.abort(); if (n.drain) n.drain(); this.nets.delete(a); } return 0;
      case 18: return n && n.head ? n.head.status : 0;
      case 17: this.netNavigate(this.netReq(a)); return 0; }
    return -1; }
  netNavigate(q) {   // navigateToURL / PPB_Flash::Navigate: GET -> window.open, POST -> a hidden form submitted to the target window
    const url = this.mapUrl(q.url), t = q.target, tgt = ['_self', '_top', '_parent'].includes(t) ? '_self' : t || '_blank'; this.log('[navigate] ' + q.method + ' ' + url + ' -> ' + tgt + '\n');
    try { if (q.method !== 'POST' && !q.body) { window.open(url, tgt); return; }
      const f = document.createElement('form'); f.method = 'POST'; f.action = url; f.target = tgt; f.style.display = 'none'; const ct = (q.headers.find((h) => /^content-type$/i.test(h[0])) || ['', ''])[1];
      if (q.body && (!ct || /x-www-form-urlencoded/i.test(ct))) for (const [k, v] of new URLSearchParams(new TextDecoder().decode(q.body))) { const i = document.createElement('input'); i.type = 'hidden'; i.name = k; i.value = v; f.appendChild(i); }
      else if (q.body) { this.log('[navigate] POST body of type ' + ct + ' cannot be sent through a form; sent without body\n'); }
      document.body.appendChild(f); f.submit(); f.remove(); } catch (e) { this.log('[navigate] failed: ' + e.message + '\n'); } }
  openUrl(url, newTab) { try { window.open(url, newTab ? '_blank' : '_self'); } catch (e) { } this.log('[navigate] ' + url + '\n'); }


  // ---- ExternalInterface (Session 49). Flash's AS3 ExternalInterface evals scripts in the page through PPB_Instance_Private::ExecuteScript (host_vfs ops 20..24); it registers AS3 callbacks with
  // __flash__addCallback(document.getElementById(objectID), name), which sets element[name] = function () { return eval(element.CallFunction(xml)); } and calls the page through
  // element.SetReturnValue / the script result. We make `eiElement` (the <canvas> by default, the <flash-wasm-player> in the polyfill) that element: it gets CallFunction (-> rt_ppb_invoke,
  // synchronous into PPP_Class_Deprecated::Call) and SetReturnValue, and every function Flash adds to it is mirrored as a method on the PepperPlayer and on `eiMirror` (the custom element).
  // candidate callback names: identifier-like strings of the SWF (ABC string pool is plain UTF-8); rt_ppb_set_cands makes the C shim probe the plugin object with HasMethod for each
  async eiCands(b) { let u = b; if (b[0] === 0x43) { const ds = new DecompressionStream('deflate'), w = ds.writable.getWriter(); w.write(b.subarray(8)); w.close(); const body = new Uint8Array(await new Response(ds.readable).arrayBuffer()); u = new Uint8Array(8 + body.length); u.set(b.subarray(0, 8)); u.set(body, 8); }
    let t = ''; for (let i = 0; i < u.length; i += 16384) t += String.fromCharCode.apply(null, u.subarray(i, i + 16384)); const set = new Set();
    for (const r of t.match(/[\x21-\x7e]{1,64}/g) || []) for (const c of [r, r.slice(1)]) if (set.size < 40000 && /^[A-Za-z_$][\w$]*$/.test(c)) set.add(c);
    if (this.EX.rt_ppb_set_cands) this.EX.rt_ppb_set_cands(this.str([...set].join('\n'))); }
  eiEnsure() { if (this.eiInit) return; this.eiInit = true; const el = this.eiElement || this.canvas; this.eiElement = el;
    if (!el.id) el.id = 'flashwasm-' + Math.random().toString(36).slice(2, 8);
    this.eiId = el.id; this.eiBase = new Set(Object.getOwnPropertyNames(el)); this.eiCbs = new Set();
    el.CallFunction = (xml) => this.callFlash(xml); el.SetReturnValue = (v) => { this.eiRet = v; }; this.eiBase.add('CallFunction'); this.eiBase.add('SetReturnValue'); }
  callFlash(xml) { const b = new TextEncoder().encode(xml), p = this.EX.malloc(b.length + 1); this.u8().set(b, p); this.u8()[p + b.length] = 0; const r = this.EX.rt_ppb_invoke(p); this.EX.free(p); return r ? this.cstr(r) : ''; }
  // Flash keeps AS3 callbacks inside its scriptable object (PPP_Class_Deprecated), not as JS functions: after every pump we ask for the property names (rt_ppb_names) and mirror each as a method that
  // sends <invoke name=.. returntype="javascript"> through CallFunction (the same XML protocol __flash__addCallback uses) and evals the answer.
  eiPoll() { const v = this.EX.rt_ppb_names_ver && this.EX.rt_ppb_names_ver(); if (v === undefined || v === this.eiVer) return; this.eiVer = v; this.eiEnsure();
    const names = new Set(this.cstr(this.EX.rt_ppb_names()).split('\n').filter((n) => n && n !== 'CallFunction' && n !== 'SetReturnValue'));
    for (const k of [...this.eiCbs]) if (!names.has(k)) { this.eiCbs.delete(k); this.eiUnexpose(k); }
    for (const k of names) if (!this.eiCbs.has(k)) { this.eiCbs.add(k); this.eiExpose(k); } }
  eiXml(v) { const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;').replace(/'/g, '&apos;');
    if (v === undefined) return '<undefined/>'; if (v === null) return '<null/>'; switch (typeof v) { case 'string': return '<string>' + esc(v) + '</string>'; case 'number': return '<number>' + v + '</number>'; case 'boolean': return v ? '<true/>' : '<false/>'; }
    if (v instanceof Date) return '<date>' + v.getTime() + '</date>'; if (Array.isArray(v)) return '<array>' + v.map((x, i) => '<property id="' + i + '">' + this.eiXml(x) + '</property>').join('') + '</array>';
    if (typeof v === 'object') return '<object>' + Object.keys(v).map((k) => '<property id="' + esc(k) + '">' + this.eiXml(v[k]) + '</property>').join('') + '</object>'; return '<null/>'; }
  callExternal(name, args) { const xml = '<invoke name="' + String(name).replace(/"/g, '&quot;') + '" returntype="javascript"><arguments>' + [...args].map((a) => this.eiXml(a)).join('') + '</arguments></invoke>';
    const r = this.callFlash(xml); if (!r) return undefined; return (0, eval)(r); }
  eiExpose(k) { const f = (...a) => this.callExternal(k, a); for (const t of [this, this.eiElement, this.eiMirror]) if (t && (!(k in t) || (t.eiOwn && t.eiOwn.has(k)))) { (t.eiOwn = t.eiOwn || new Set()).add(k); t[k] = f; }
    this.log('[ExternalInterface] callback ' + k + ' registered\n'); this.eiElement && this.eiElement.dispatchEvent && this.eiElement.dispatchEvent(new CustomEvent('flashwasm-callback', { detail: { name: k } })); }
  eiUnexpose(k) { for (const t of [this, this.eiElement, this.eiMirror]) if (t && t.eiOwn && t.eiOwn.has(k)) { t.eiOwn.delete(k); delete t[k]; } }
  // ---- LocalConnection across player instances (Sessions 50, 51): see runtime/ppb_shim.c "LocalConnection bridge". BroadcastChannel 'flashwasm-localconnection' links every player of the origin (same page or other tabs).
  // host_vfs op 25: a message was written to this player's LC slot (blob at a, length b: t,a,b + AMF) -> broadcast; op 26: an injected message was consumed here -> ack its sender;
  // op 27: the connection registry of channel c changed (a, b bytes) -> broadcast (re-sent every 2 s as a heartbeat, entries of silent players expire after 7 s). Incoming: rt_lc_in(3 message | 4 ack | 5 merged remote registries).
  lcInit() { if (this.lcBC || typeof BroadcastChannel === 'undefined' || /[?&]lcbridge=0/.test(location.search)) return;
    this.lcId = Math.random().toString(36).slice(2); this.lcFrom = []; this.lcMine = new Map(); this.lcRemote = new Map();
    const bc = this.lcBC = new BroadcastChannel('flashwasm-localconnection'); const ex = () => this.EX && this.EX.rt_lc_in;
    const call = (kind, d) => { if (!d) return this.EX.rt_lc_in(kind, 0, 0); const p = this.EX.malloc(d.length + 4); this.u8().set(d, p); try { return this.EX.rt_lc_in(kind, p, d.length); } finally { this.EX.free(p); } };
    this.lcPush = () => { if (!ex()) return; const now = Date.now(), parts = []; let n = 0;
      for (const [f, ch] of this.lcRemote) for (const [c, r] of ch) { if (now - r.t > 7000) { ch.delete(c); continue; } const d = r.d.subarray(0, Math.max(0, r.d.length - 1)); if (d.length > 1) { parts.push(d); n += d.length; } }
      const out = new Uint8Array(n + 2); let o = 0; for (const d of parts) { out.set(d, o); o += d.length; }
      const key = out.join(); if (key !== this.lcPushed) { this.lcPushed = key; call(5, out); } };
    const post = (m) => { try { bc.postMessage(Object.assign({ from: this.lcId }, m)); } catch (e) {} };
    this.lcSendRegs = () => { for (const [c, d] of this.lcMine) post({ t: 'reg', c, d }); };
    bc.onmessage = (e) => { const m = e.data; if (!m || m.from === this.lcId || !ex()) return;
      if (m.t === 'msg') { if (call(3, m.d)) this.lcFrom.push(m.from); }
      else if (m.t === 'ack') { if (m.to === this.lcId) call(4, null); }
      else if (m.t === 'reg') { let ch = this.lcRemote.get(m.from); if (!ch) this.lcRemote.set(m.from, ch = new Map()); ch.set(m.c, { d: m.d, t: Date.now() }); this.lcPush(); }
      else if (m.t === 'bye') { this.lcRemote.delete(m.from); this.lcPush(); }
      else if (m.t === 'hello') this.lcSendRegs(); };
    this.lcTimer = setInterval(() => { this.lcSendRegs(); this.lcPush && this.lcPush(); }, 2000);
    typeof addEventListener === 'function' && addEventListener('pagehide', () => post({ t: 'bye' })); post({ t: 'hello' }); this.lcPostFn = post; }
  lcOp(op, a, b, c) { this.lcInit(); if (!this.lcBC) return 0;
    if (op === 25) this.lcPostFn({ t: 'msg', d: this.u8().slice(a, a + b) });
    else if (op === 27) { const d = this.u8().slice(a, a + b); this.lcMine.set(c, d); this.lcPostFn({ t: 'reg', c, d }); }
    else { const to = this.lcFrom.shift(); if (to) this.lcPostFn({ t: 'ack', to }); }
    return 0; }
  eiOp(op, a, b, c) {
    this.eiEnsure(); const m = this.u8();
    switch (op) {
      case 20: { const script = this.cstr(a); let r, t = 0; this.eiRes = null;
        try { r = (0, eval)(script); } catch (e) { r = String(e && e.message || e); t = 6; this.log('[ExternalInterface] script threw: ' + r + '\n'); }
        if (t !== 6) { if (r === undefined) t = 0; else if (r === null) t = 1; else if (typeof r === 'boolean') { t = 2; r = r ? 1 : 0; } else if (typeof r === 'number') { if (Number.isInteger(r) && Math.abs(r) < 2147483648) t = 3; else t = 4; } else if (typeof r === 'string') t = 5; else t = 0; }
        this.eiRes = { t, r }; return t; }
      case 21: { const bs = new TextEncoder().encode(String(this.eiRes.r)); m.set(bs.subarray(0, b - 1), a); return bs.length; }
      case 22: return this.eiRes.r | 0;
      case 23: return new TextEncoder().encode(String(this.eiRes.r)).length;
      case 24: this.dv().setFloat64(a, this.eiRes.r, true); return 0; }
    return -1; }

  async deliver(ev) { // runs on the main plugin context, only from tick() while no other host call is active
    const d = this.dv(), EX = this.EX;
    if (ev && ev.view) { this.applyView(ev.view); if (this.pppInst) await this.rhc(0, d.getUint32(this.pppInst + 8, true), 2, 1, EX.rt_ppb_view(), 0, 0); return; }
    if (typeof ev === 'string') { if (this.pppInst) await this.rhc(0, d.getUint32(this.pppInst + 12, true), 2, 1, ev === 'focus1' ? 1 : 0, 0, 0); return; }
    if (!this.pppInput) return;
    const r = EX.rt_ppb_input_new(ev[0], ev[1], ev[2], ev[3], ev[4], ev[5], ev[6], ev[7] === null ? 0 : this.str(ev[7]));
    const h = d.getUint32(this.pppInput, true); this.lastInput = (await this.rhc(0, h, 2, 1, r, 0, 0)) >>> 0; this.nev = (this.nev || 0) + 1; this.canvas.dataset.events = this.nev;
  }
  pause() { if (this.paused || !this.running) return; this.paused = true; const c = this.audio && this.audio.ctx; if (c && c.suspend) c.suspend(); }
  resume() { if (!this.paused) return; this.paused = false; const c = this.audio && this.audio.ctx; if (c && c.resume) c.resume(); }
  tick() {
    if (!this.running) return;
    if (this.paused) { setTimeout(() => this.tick(), 50); return; }
    if (!this.busy && this.evq && this.evq.length) { this.busy = true; const ev = this.evq.shift(); this.deliver(ev).then(() => { this.busy = false; }, (e) => { this.log('input failed: ' + e.message + '\n'); this.busy = false; }); }
    else if (!this.busy) { this.busy = true; this.rhc(1, 0, 0, 0, 0, 0, 0).then(() => { this.busy = false; this.eiPoll(); }, (e) => { { this.log('pump failed: ' + e.message + '\n'); if (!this.stk) { this.stk = 1; for (const l of (e.stack || '').split('\n').slice(0, 14)) this.log('  ' + l.replace(/http:\/\/[^\/]+\/assets\//, '') + '\n'); } }; this.busy = false; }); }
    // next pump: whichever comes first of the display refresh (rAF, vsync-aligned frame pacing) and a 4 ms timer (rAF is throttled in background tabs)
    let fired = false; const go = () => { if (fired) return; fired = true; clearTimeout(this.timer); this.tick(); };
    this.timer = setTimeout(go, 4); if (typeof requestAnimationFrame === 'function') requestAnimationFrame(go);
  }
}
if (typeof window !== 'undefined') window.PepperPlayer = PepperPlayer;
