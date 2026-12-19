// Browser host for the PPAPI (Pepper) Flash Player: PPP_* sequence + Stage3D via PPB_Graphics3D/PPB_OpenGLES2 -> WebGL (web/gles2.js).
// usage: const p = new PepperPlayer(canvas, {base:'assets/', elfName:'pp.elf', jsonName:'pp.json'}); await p.load(); await p.startPP(bytes, 'movie.swf');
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
      host_fetch: new WebAssembly.Suspending(async (urlp, outp) => { try { let u = self.cstr(urlp); const sw = new URL(new URLSearchParams(location.search).get('swf') || '', location.href); if (u.startsWith('http://localhost/')) u = new URL(u.slice(17), sw).href;
        const r = await fetch(u); if (!r.ok) return -r.status; const b = new Uint8Array(await r.arrayBuffer()); const p = self.EX.malloc(b.length + 1); self.u8().set(b, p); const d = self.dv(); d.setUint32(outp, p, true); d.setUint32(outp + 4, b.length, true); return b.length; } catch (e) { return -1; } }),
      // in-memory VFS persistence (ppb_shim.c PPB_Flash_File_ModuleLocal): localStorage 'ppvfs:<path>' = base64 data ('dir/' keys = directories)
      host_vfs: (op, a, b, c) => { try { if (op === 5) { const tx = new TextDecoder().decode(self.u8().slice(a, a + b)); if (self.onTrace) self.onTrace(tx); else self.log('[trace] ' + tx); return 0; } const LS = globalThis.localStorage, P = 'ppvfs:';
        if (op === 0) { self.vfsKeys = []; for (let i = 0; i < LS.length; i++) { const k = LS.key(i); if (k.startsWith(P)) self.vfsKeys.push(k); } return self.vfsKeys.length; }
        if (op === 1) { const k = self.vfsKeys[a], v = atob(LS.getItem(k) || ''); const d = new Uint8Array(v.length); for (let i = 0; i < v.length; i++) d[i] = v.charCodeAt(i); self.vfsData = d;
          const p = new TextEncoder().encode(k.slice(P.length)); if (p.length + 1 > c) return -1; self.u8().set(p, b); self.u8()[b + p.length] = 0; return d.length; }
        if (op === 2) { self.u8().set(self.vfsData, b); return 0; }
        if (op === 3) { const d = self.u8().subarray(b, b + c); let s2 = ''; for (let i = 0; i < d.length; i += 8192) s2 += String.fromCharCode.apply(null, d.subarray(i, i + 8192)); LS.setItem(P + self.cstr(a), btoa(s2)); return 0; }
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
  async startPP(swfBytes, swfName = 'movie.swf') {
    this.sigs = await (await fetch(this.base + 'gles2_sigs.json')).json(); this.sigsP = true;
    const ex = this.EX, dv = () => this.dv(), J = this.J, TLS = 0x0e000000, ex_ = J.exports;
    this.W = 320; this.H = 240; this.heap = 0x0c000000; this.vfs['/' + swfName] = swfBytes; this.dbgOpen = /[?&]dbgopen/.test(location.search); this.vfs['/etc/adobe/mms.cfg'] = new TextEncoder().encode(/[?&]jit=1/.test(location.search) ? 'AS3OSR=0\nAS3Inline=0\n' : 'AS3JIT=0\nAS3OSR=0\nAS3Inline=0\n'); this.vfs['/etc/adobe/mm.cfg'] = new TextEncoder().encode('ErrorReportingEnable=1\n');   // trace() capture: NOTES Session 15
    let sp = 0x0f000000 - 64; this.w('esp', sp); this.w('gs_base', TLS); this.w('fs_base', TLS); dv().setUint32(TLS, TLS, true); this.w('esp', sp - 0x1000);
    if (/[?&]jit=1/.test(location.search) && window.NJit && !/[?&]nojitx/.test(location.search)) { this.jit = new NJit(this); this.jit.reserve(); }
    if (ex.rt_libc_init) ex.rt_libc_init();
    const EXs = this.EX; EXs.rt_set_jspi(1);
    const rhc = WebAssembly.promising(EXs.rt_host_call); this.promisingThread = WebAssembly.promising(EXs.rt_thread_main); this.rhc = rhc;
    const callx = async (addr, ...a) => (await rhc(0, addr, a.length, a[0] >>> 0, a[1] >>> 0, a[2] >>> 0, a[3] >>> 0)) >>> 0;
    const str = this.str.bind(this), alloc = this.alloc.bind(this);
    this.mark('startPP_begin'); await callx(J.init); for (const f of J.init_array) if (f && f !== 0xffffffff) await callx(f);
    if (/[?&]trace/.test(location.search) && ex.rt_ppb_trace) ex.rt_ppb_trace(1);
    this.mark('libc_init_done'); await callx(ex_.PPP_InitializeModule, 0x1234, ex.rt_ppb_get_fn()); this.mark('initmodule_done');
    const ppp = await callx(ex_.PPP_GetInterface, str('PPP_Instance;1.1'));
    const an = alloc(16), av = alloc(16); [['src', '/' + swfName], ['width', '320'], ['height', '240'], ['wmode', this.wmode === 'opaque' ? 'direct' : this.wmode]].forEach(([k, v], i) => { dv().setUint32(an + 4 * i, str(k), true); dv().setUint32(av + 4 * i, str(v), true); });
    this.pppInst = ppp; this.pppInput = await callx(ex_.PPP_GetInterface, str('PPP_InputEvent;0.1'));
    const ld = ex.rt_ppb_doc_loader(str('/' + swfName));
    await callx(dv().getUint32(ppp, true), 1, 4, an, av);
    await callx(dv().getUint32(ppp + 8, true), 1, ex.rt_ppb_view()); await callx(dv().getUint32(ppp + 12, true), 1, 1);
    await callx(dv().getUint32(ppp + 16, true), 1, ld);
    this.mark('didcreate_done'); this.running = true; this.tick();
  }
  // PPP_InputEvent: DOM events -> PP_InputEvent resources (rt_ppb_input_new) -> HandleInputEvent, serialised with the pump in tick()
  attach() {
    const c = this.canvas; this.evq = []; c.tabIndex = 0;
    const mods = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0) | (e.buttons & 1 ? 64 : 0) | (e.buttons & 4 ? 128 : 0) | (e.buttons & 2 ? 256 : 0);
    const pos = (e) => { const r = c.getBoundingClientRect(); return [Math.floor((e.clientX - r.left) * c.width / r.width), Math.floor((e.clientY - r.top) * c.height / r.height)]; };
    const btn = (e) => [0, 1, 2][e.button] ?? 0;
    const mouse = (type) => (e) => { const [x, y] = pos(e); this.evq.push([type, mods(e), btn(e), x, y, type <= 1 ? (e.detail || 1) : 0, 0, null]); e.preventDefault(); };
    // Drag capture: pointer capture on pointerdown routes the following mousemove/mouseup to the canvas even outside it (Chrome and Firefox);
    // pos() is unclamped so Flash sees coordinates outside the stage. A window-level mouseup/blur fallback releases a stuck button.
    this.heldBtn = 0;
    c.addEventListener('pointerdown', (e) => { if (e.pointerType === 'mouse') { this.heldBtn |= 1 << e.button; try { c.setPointerCapture(e.pointerId); } catch (_) {} } });
    const rel = (e) => { if (e.pointerType === 'mouse') { this.heldBtn &= ~(1 << e.button); try { c.releasePointerCapture(e.pointerId); } catch (_) {} } };
    c.addEventListener('pointerup', rel); c.addEventListener('pointercancel', rel);
    window.addEventListener('mouseup', (e) => { if (e.target !== c && this.heldBtn & (1 << e.button)) { this.heldBtn &= ~(1 << e.button); mouse(1)(e); } }, true);   // fallback when capture was refused
    c.addEventListener('mousedown', (e) => { c.focus(); mouse(0)(e); }); c.addEventListener('mouseup', (e) => { this.heldBtn &= ~(1 << e.button); mouse(1)(e); }); c.addEventListener('mousemove', mouse(2));
    c.addEventListener('mouseenter', mouse(3)); c.addEventListener('mouseleave', mouse(4));
    c.addEventListener('contextmenu', (e) => { e.preventDefault(); e.stopPropagation(); this.contextMenu(e.clientX, e.clientY); });
    // Cursors: PPB_CursorControl(Dev);0.4 SetCursor / PPB_MouseCursor;1.0 SetCursor are not implemented in the C shim; their unhandled-call log line carries (instance, type, custom image) which we turn into canvas.style.cursor.
    const CUR = ['default', 'crosshair', 'pointer', 'text', 'wait', 'help', 'e-resize', 'n-resize', 'ne-resize', 'nw-resize', 's-resize', 'se-resize', 'sw-resize', 'w-resize', 'ns-resize', 'ew-resize', 'nesw-resize', 'nwse-resize', 'col-resize', 'row-resize', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'all-scroll', 'move', 'vertical-text', 'cell', 'context-menu', 'alias', 'progress', 'no-drop', 'copy', 'none', 'not-allowed', 'zoom-in', 'zoom-out', 'grab', 'grabbing'];
    const ol = this.log; this.cursorLog = 0;
    this.log = (s) => { const m = /PPB_(?:CursorControl\(Dev\);0\.4|MouseCursor;1\.0)\[\d\] SetCursor a0=\w+ a1=(\w+) a2=(\w+)/.exec(s);
      if (m) { const t = m[1] | 0, css = t === -1 ? 'default' : (CUR[t] || 'default'); this.cursorLog++; if (c.style.cursor !== css) { c.style.cursor = css; ol.call(this, 'cursor type ' + t + ' -> ' + css + '\n'); } this.lastCursorType = t; return; }   // custom image (type -1) needs the C shim to read the image resource: falls back to the arrow
      return ol.call(this, s); };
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
  // Right-click menu (Windows 7 look, web/ctxmenu.js). Flash's own menu (PPB_Flash_Menu) is shown instead when the C shim forwards it (this.flashMenu), else the default host menu.
  async contextMenu(x, y) {
    if (!window.FlashContextMenu) return;
    const q = this.quality || 'high';
    const items = [{ id: 'q', label: 'Quality', children: ['low', 'medium', 'high'].map((k) => ({ id: 'q:' + k, group: 'q', checked: q === k, label: k[0].toUpperCase() + k.slice(1) })) },
      { id: 'settings', label: 'Settings...', divider: true }, { id: 'about', label: 'About Flash WASM' }];
    if (this.flashMenu) items.splice(0, items.length, ...this.flashMenu);
    const it = await window.FlashContextMenu.show(x, y, items); this.canvas.dataset.menu = it ? it.id : 'cancel';
    if (!it) return; if (/^q:/.test(it.id)) this.quality = it.id.slice(2);
    if (it.id === 'about') alert('Flash WASM: Adobe Flash Player 32 (PPAPI) lifted to WebAssembly.');
    if (this.onMenu) this.onMenu(it);
  }
  async deliver(ev) { // runs on the main plugin context, only from tick() while no other host call is active
    const d = this.dv(), EX = this.EX;
    if (typeof ev === 'string') { if (this.pppInst) await this.rhc(0, d.getUint32(this.pppInst + 12, true), 2, 1, ev === 'focus1' ? 1 : 0, 0, 0); return; }
    if (!this.pppInput) return;
    const r = EX.rt_ppb_input_new(ev[0], ev[1], ev[2], ev[3], ev[4], ev[5], ev[6], ev[7] === null ? 0 : this.str(ev[7]));
    const h = d.getUint32(this.pppInput, true); this.lastInput = (await this.rhc(0, h, 2, 1, r, 0, 0)) >>> 0; this.nev = (this.nev || 0) + 1; this.canvas.dataset.events = this.nev;
  }
  tick() {
    if (!this.running) return;
    if (!this.busy && this.evq && this.evq.length) { this.busy = true; const ev = this.evq.shift(); this.deliver(ev).then(() => { this.busy = false; }, (e) => { this.log('input failed: ' + e.message + '\n'); this.busy = false; }); }
    else if (!this.busy) { this.busy = true; this.rhc(1, 0, 0, 0, 0, 0, 0).then(() => { this.busy = false; }, (e) => { { this.log('pump failed: ' + e.message + '\n'); if (!this.stk) { this.stk = 1; for (const l of (e.stack || '').split('\n').slice(0, 14)) this.log('  ' + l.replace(/http:\/\/[^\/]+\/assets\//, '') + '\n'); } }; this.busy = false; }); }
    // next pump: whichever comes first of the display refresh (rAF, vsync-aligned frame pacing) and a 4 ms timer (rAF is throttled in background tabs)
    let fired = false; const go = () => { if (fired) return; fired = true; clearTimeout(this.timer); this.tick(); };
    this.timer = setTimeout(go, 4); if (typeof requestAnimationFrame === 'function') requestAnimationFrame(go);
  }
}
if (typeof window !== 'undefined') window.PepperPlayer = PepperPlayer;
