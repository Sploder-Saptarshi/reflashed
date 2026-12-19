// "Real threads" (no-JSPI) variant of the PPAPI player (docs/NOTES.md Session 29). Flash runs on a SHARED WebAssembly.Memory in Web Workers, drawing to an OffscreenCanvas.
// No WebAssembly.Suspending/promising: blocking = Atomics.wait. Opt-in: web/pp_t.html + web/pptest_t.js; the JSPI build is untouched.
//  threads=0 (stage 1): one worker runs everything, libc_shim in its old cooperative non-JSPI mode (threads abort when they block).
//  threads=N (stage 2): worker 0 = host/main Flash thread, N pooled workers run the spawned Flash pthreads. The lifted code keeps the x86 registers in shared linear memory,
//   so only ONE worker runs guest code at a time (a ticket-lock "baton"); host_block releases the baton, Atomics.waits and re-takes it; libc_shim's JSPI-mode code
//   (jblock/ctx_save/ctx_load, which already saves registers/SP/setjmp state across a suspension) is reused unchanged (rt_set_jspi(1)).
'use strict';
const HAD0 = { suspending: typeof WebAssembly.Suspending, promising: typeof WebAssembly.promising };   // what the browser offered (Chromium 158 ignores --js-flags=--no-experimental-wasm-jspi)
if (!/[?&]keepjspi/.test(location.search)) { delete WebAssembly.Suspending; delete WebAssembly.promising; }   // emulate a browser without JSPI (Safari): nothing below may need them
const HAD = { suspending: typeof WebAssembly.Suspending, promising: typeof WebAssembly.promising };
const NTHREADS = +(new URLSearchParams(location.search).get('threads') || 0);
const KEY = 16, WOKEN = 48, SEQ = 80, JOB = 112;   // Int32 slots of the shared sync array S, indexed by worker role (0 = host worker, 1..N = pool)
const PROF = /[?&]prof/.test(location.search) ? { ev: [], pump: [], raf: 0, tmr: 0 } : null;   // &prof: record host_block events + pump timings (docs/NOTES.md Session 33)
let PB = null;   // shared profile ring (page-allocated): 8 int32 per record [type(1 block,2 wake), role, key, ms, t*10, waited*10, acq*10, ret]
const prec = (ty, key, ms, t, w, a, r) => { const i = Atomics.add(PB, 0, 8) + 8; if (i + 8 > PB.length) return; PB[i] = ty; PB[i + 1] = ROLE; PB[i + 2] = key; PB[i + 3] = ms; PB[i + 4] = Math.round(t * 10); PB[i + 5] = Math.round(w * 10); PB[i + 6] = Math.round(a * 10); PB[i + 7] = r; };
let MENU = null;   // shared cell the page writes the Flash-menu pick to ([0] flag, [1] ok, [2] id): the main thread sits in PPB_Flash_MessageLoop Run's nested loop (rt_sleep_ms -> host_block) and cannot receive postMessage (Session 52)
let S = null, ROLE = 0, held = false, heldAt = 0, JITO = null, JL = null, JB = null;
// ticket lock: S[0] next ticket, S[1] now serving, S[2] wait-sequence counter
const acq = () => { const t = Atomics.add(S, 0, 1); for (;;) { const s = Atomics.load(S, 1); if (s === t) break; Atomics.wait(S, 1, s); } held = true; if (JITO) JITO.sync(); heldAt = performance.now(); Atomics.add(S, 190 + ROLE, 1); if (Atomics.add(S, 3, 1) !== 0) postMessage({ type: 'log', s: '[BATON VIOLATED role ' + ROLE + ']\n', role: ROLE }); };   // S[3] = workers inside guest code (must be <= 1)
const rel = () => { if (!held) postMessage({ type: 'log', s: '[rel without baton role ' + ROLE + ']\n', role: ROLE }); Atomics.sub(S, 3, 1); Atomics.add(S, 170 + ROLE, Math.round((performance.now() - heldAt) * 1000)); held = false; Atomics.add(S, 1, 1); Atomics.notify(S, 1); };
const withBaton = (f) => (...a) => { if (!S || held) return f(...a); acq(); try { return f(...a); } finally { rel(); } };
if (!WebAssembly.Suspending) WebAssembly.Suspending = class { constructor(f) { return f; } };   // lets PepperPlayer.envOverrides() be reused; the blocking imports are replaced below
if (!WebAssembly.promising) WebAssembly.promising = (f) => async (...a) => withBaton(f)(...a);   // host -> guest entry points take the baton
// TextDecoder.decode / crypto.getRandomValues reject views on a SharedArrayBuffer: copy first
const _dec = TextDecoder.prototype.decode; TextDecoder.prototype.decode = function (v, o) { if (v && v.buffer instanceof SharedArrayBuffer) v = new Uint8Array(v).slice(); return _dec.call(this, v, o); };
const _grv = crypto.getRandomValues.bind(crypto); crypto.getRandomValues = (a) => { if (a.buffer instanceof SharedArrayBuffer) { const t = new Uint8Array(a.byteLength); _grv(t); new Uint8Array(a.buffer, a.byteOffset, a.byteLength).set(t); return a; } return _grv(a); };
self.window = self;   // player.js/pp.js assign window.FlashPlayer
importScripts('gles2.js', 'player.js', 'pp.js', 'jit.js');
// JIT in the threads build (docs/NOTES.md Session 35). Every worker has its own instance and therefore its own indirect function table, but the C-side caches (jc_*, ci_*) in the shared memory hold table indices.
// So the table indices come from one shared counter, and every translation / invalidation is appended to a shared log (JL: Int32 view of a page-allocated SAB: [0]=end word, [1]=next table index, [2]=slot end, [3]=slot base;
// records: [type,nwords,...]: 1 install {t,idx0,idx2,nWasm,nWb,nSegs,(lo,hi,0)*nSegs, bytes...}, 2 drop {t}, 3 exec region {base,len}). Guest code only runs under the baton, so there is one writer at a time, and each worker
// replays the log in acq() before it runs guest code: it compiles the module on its own instance and puts it into its own table (same index everywhere).
if (/[?&]jit=1/.test(location.search) && self.NJit) {
  const Base = self.NJit;
  class ThreadJit extends Base {
    constructor(p) { super(p); this.rd = 8; this.syncMs = 0; this.syncN = 0; JITO = this; }
    reserve() { super.reserve(); if (ROLE === 0) { JL[1] = this.slot; JL[2] = this.slotEnd; JL[3] = this.slot; Atomics.store(JL, 0, 8); } }
    alloc() { const i = Atomics.add(JL, 1, 1); if (i >= JL[2]) throw new Error('jit table full'); return i; }
    append(w, bytes) { const end = Atomics.load(JL, 0), n = w.length + ((bytes.reduce((a, b) => a + b.length, 0) + 3) >> 2); if (end + n > JL.length) throw new Error('jit log full'); JL.set(w, end); let o = (end + w.length) * 4; for (const b of bytes) { JB.set(b, o); o += b.length; } JL[end + 1] = n; Atomics.store(JL, 0, end + n); this.rd = end + n; }
    publish(t, bytes, idx0, wbU, idx2) { const segs = this.fn.get(t).segs; this.append([1, 0, t, idx0, idx2, bytes.length, wbU ? wbU.length : 0, segs.length, ...segs.flatMap(([lo, hi]) => [lo, hi, 0])], [bytes, ...(wbU ? [wbU] : []), ...segs.map((g) => g[2])]); }
    translate(t) { this.sync(); return super.translate(t); }
    prot(base, len, prot) { this.sync(); const before = [...this.fn.keys()], r = super.prot(base, len, prot);
      if (prot & 4) this.append([3, 0, base >>> 0, len >>> 0], []); for (const t of before) if (!this.fn.has(t)) this.append([2, 0, t], []); return r; }
    sync() { const end = Atomics.load(JL, 0); if (end <= this.rd) return; const t0 = performance.now();
      if (!this.chk && JL[3]) { this.chk = 1; if (this.slot !== JL[3]) say('[jit] table slot base differs: ' + this.slot + ' vs ' + JL[3] + '\n'); }
      while (this.rd < end) { const w = this.rd, ty = JL[w]; this.rd += JL[w + 1];
        try {
          if (ty === 1) { const t = JL[w + 2], i0 = JL[w + 3], i2 = JL[w + 4], nw = JL[w + 5], nb = JL[w + 6], ns = JL[w + 7]; let o = (w + 8 + 3 * ns) * 4; const bytes = JB.slice(o, o + nw); o += nw; const wbU = nb ? JB.slice(o, o + nb) : null; o += nb; const segs = [];
            for (let k = 0; k < ns; k++) { const lo = JL[w + 8 + 3 * k], hi = JL[w + 9 + 3 * k]; segs.push([lo, hi, JB.slice(o, o + hi - lo)]); o += hi - lo; }
            this.install(bytes, i0, wbU, i2); this.fn.set(t, { idx: nb ? i2 : i0, segs }); this.syncN++; }
          else if (ty === 2) { this.fn.delete(JL[w + 2]); this.stats.inval++; }
          else if (ty === 3) { const base = JL[w + 2] >>> 0, len = JL[w + 3] >>> 0; if (!this.regions.some((r) => r.base <= base && base + len <= r.end)) this.regions.push({ base, end: base + len }); for (const [t] of this.bad) if (t >= base && t < base + len) this.bad.delete(t); }
        } catch (e) { say('[jit] replay failed: ' + e.message + '\n'); } }
      this.syncMs += performance.now() - t0; }
  }
  self.NJit = ThreadJit;
}
// VFS persistence: localStorage does not exist in workers. host_vfs (pp.js) uses globalThis.localStorage synchronously, so a shim forwards each call to the page (postMessage {type:'ls'}),
// which owns the real localStorage, and blocks on a per-worker shared reply buffer (Atomics.wait) until the page answers. Keys are listed once per host_vfs op 0 (cached for key(i)).
const prb = new SharedArrayBuffer(1 << 23), PR = new Int32Array(prb, 0, 2), PRB = new Uint8Array(prb, 8); let lskeys = [];
// synchronous request to the page (Atomics.wait on the shared reply buffer): localStorage ops ('keys','get','set','del') and ExternalInterface ExecuteScript ('ei', Session 52)
const pageCall = (op, k, v, tmo) => { Atomics.store(PR, 0, 0); postMessage({ type: 'ls', op, k, v, rb: prb }); if (Atomics.wait(PR, 0, 0, tmo || 10000) === 'timed-out') return null; const n = PR[1]; return n < 0 ? null : new TextDecoder().decode(PRB.slice(0, n)); };
if (typeof localStorage === 'undefined') {
  const call = pageCall;
  globalThis.localStorage = { get length() { lskeys = JSON.parse(call('keys') || '[]'); return lskeys.length; }, key: (i) => lskeys[i] ?? null, getItem: (k) => call('get', k), setItem: (k, v) => { if (call('set', k, v) === null) throw new Error('localStorage proxy failed'); }, removeItem: (k) => { call('del', k); } };
}
let lbuf = '', ltimer = 0;   // batched + capped: unthrottled per-call log postMessages (CallOnMainThread spam) flooded the page's main thread
const say = (s) => { if (/CallOnMainThread/.test(s) && !/[?&]verbose/.test(location.search)) return; lbuf = (lbuf + s).slice(-8000); if (!ltimer) ltimer = setTimeout(() => { ltimer = 0; postMessage({ type: 'log', s: lbuf, role: ROLE }); lbuf = ''; }, 1000); };
class ThreadPlayer extends PepperPlayer {
  constructor(canvas, opts) { super(canvas, opts); this.memory = opts.memory; this.evq = []; }
  tick() { if (!PROF) return super.tick(); if (!this.running) return; if (!this.busy) { const t = performance.now(); const o = this.rhc; if (!this._w) { this._w = 1; this.rhc = (...a) => { const t0 = performance.now(); return o(...a).finally(() => { PROF.pump.push([Math.round(t0), a[0], +(performance.now() - t0).toFixed(1)]); }); }; } } return super.tick(); }
  audioWrite(p, frames, rate, ch, bytes) { if (bytes !== 2) return; const b = new Int16Array(frames * ch); b.set(new Int16Array(this.memory.buffer, p, frames * ch)); postMessage({ type: 'audio', pcm: b.buffer, frames, rate, ch }, [b.buffer]); }   // no AudioContext in workers: PCM goes to the page (web/pp_t.html), same scheduling as PepperPlayer.audioWrite
  attach() { this.evq = []; this.hookCursor((css) => postMessage({ type: 'cursor', css })); }   // input: the page owns the canvas element and forwards DOM events (type 'ev' messages, web/pp_t.html) into this queue, delivered by PepperPlayer.tick()
  hostGL(name, argp) { if (!this.canvas) { if (!this.offGL) { this.offGL = 1; say('[warn] host_gl(' + name + ') from a worker without the GL context (not forwarded yet)\n'); } return 0; } const t0 = performance.now(); try { return super.hostGL(name, argp); } finally { const g = (self.__gl = self.__gl || { n: 0, ms: 0 }); g.n++; g.ms += performance.now() - t0; } }
  envOverrides() {
    const e = super.envOverrides(), cell = new Int32Array(new SharedArrayBuffer(4)), self = this;
    if (!S) e.host_block = (key, ms) => { Atomics.wait(cell, 0, 0, ms < 0 ? Infinity : ms); self.menuPoll(); return 110; };
    else {
      // block: publish (key, seq), release the baton, Atomics.wait on our WOKEN slot (timeout = ms), re-take the baton. Return 0 if woken, 110 on timeout (same contract as the JSPI host_block).
      e.host_block = (key, ms) => { if (ms === 0 && !key && Atomics.load(S, 0) - Atomics.load(S, 1) === 1) return 110;   // pure yield and nobody queued for the baton: skip the release/re-take round trip
        S[KEY + ROLE] = key; Atomics.store(S, WOKEN + ROLE, 0); S[SEQ + ROLE] = Atomics.add(S, 2, 1); rel();
        const t0 = performance.now(); Atomics.wait(S, WOKEN + ROLE, 0, ms < 0 ? Infinity : ms); const t1 = performance.now(); acq(); const st = (self.__st = self.__st || { n: 0, wait: 0, acq: 0, ms: 0 }); st.n++; st.wait += t1 - t0; st.acq += performance.now() - t1; st.ms += ms > 0 ? ms : 0; /* stats for the probe */ S[KEY + ROLE] = 0; self.menuPoll(); const r = Atomics.load(S, WOKEN + ROLE) ? 0 : 110; if (PROF) prec(1, key, ms, t0, t1 - t0, performance.now() - t1, r); return r; };
      e.host_wake = (key, n) => { if (!key) return; if (PROF) prec(2, key, n, performance.now(), 0, 0, 0); const w = []; for (let r = 0; r <= NTHREADS; r++) if (S[KEY + r] === key && !Atomics.load(S, WOKEN + r)) w.push(r);
        w.sort((a, b) => S[SEQ + a] - S[SEQ + b]); for (const r of (n < 0 ? w : w.slice(0, n))) { S[KEY + r] = 0; Atomics.store(S, WOKEN + r, 1); Atomics.notify(S, WOKEN + r); } };
      e.host_spawn = (idx) => { for (let r = 1; r <= NTHREADS; r++) if (!S[JOB + r] && !S[160 + r]) { S[160 + r] = 1; Atomics.store(S, JOB + r, idx + 1); Atomics.notify(S, JOB + r); return; } say('[error] no free pool worker for thread ' + idx + '\n'); };
    }
    if (!JL) { e.host_jit = () => 0; e.host_jit_prot = () => 0; }   // &jit=1: the base class imports (pp.js) call player.jit; the WebAssembly.Suspending shim above makes them synchronous
    e.host_fetch = (urlp, outp) => { const was = held; let b = null, u = self.cstr(urlp);   // sync XHR (workers may); the baton is released around the request so other Flash threads keep running
      if (was) rel();
      try { const sw = new URL(new URLSearchParams(location.search).get('swf') || '', location.href); if (u.startsWith('http://localhost/')) u = new URL(u.slice(17), sw).href;
        const x = new XMLHttpRequest(); x.open('GET', u, false); x.responseType = 'arraybuffer'; x.send(); b = x.status === 200 ? new Uint8Array(x.response) : -(x.status || 1); } catch (er) { b = -1; } finally { if (was) acq(); }
      if (typeof b === 'number') return b;
      const p = self.EX.malloc(b.length + 1); self.u8().set(b, p); const d = self.dv(); d.setUint32(outp, p, true); d.setUint32(outp + 4, b.length, true); return b.length; };
    return e;
  }
  // URLRequest networking on the threads build: sync XHR at Open (the baton is KEPT: releasing it around the XHR crashed the renderer, other Flash threads wait), the whole body buffered; headers/status/cookies/POST work as in pp.js, progress is 0 -> 100% at once
  netStart(id, sp) { this.nets = this.nets || new Map(); const was = held, q = this.netReq(sp), n = { id, head: null, err: false, q: [], qb: 0, done: true, recv: 0, total: -1, sent: q.body ? q.body.length : 0, tot: q.body ? q.body.length : 0, ac: { abort() {} } }; this.nets.set(id, n);
    try { const url = this.mapUrl(q.url), x = new XMLHttpRequest(); x.open(q.method, url, false); x.responseType = 'arraybuffer'; x.withCredentials = !!q.cred || this.netCreds();
      for (const [k, v] of q.headers) { try { x.setRequestHeader(k, v); } catch (e) { } }
      x.send(q.body && q.method !== 'GET' && q.method !== 'HEAD' ? q.body : null);
      if (!x.status) n.err = true;
      else { const b = new Uint8Array(x.response), h = x.getAllResponseHeaders().split(/\r?\n/).filter((l) => l).join('\n'); n.q.push(b); n.qb = n.recv = n.total = b.length; n.head = { status: x.status, text: x.statusText, url: x.responseURL === url ? q.url : x.responseURL || q.url, headers: h ? h + '\n' : '' }; } }
    catch (e) { n.err = true; }
    return 0; }
  // ExternalInterface (Session 52): the worker has no DOM, so ExecuteScript (host_vfs op 20) is a synchronous round trip to the page (pageCall 'ei': page evals, answers JSON {t,r}); ops 21..24 read the result as in pp.js.
  // Page -> AS3 calls arrive as {type:'ei-call'} messages handled between wasm calls (callExternal -> rt_ppb_invoke under the baton) and answer {type:'ei-ret'}: they are ASYNC (Promise) on the page side, because the page cannot block on the worker.
  eiOp(op, a, b, c) { if (op !== 20) return super.eiOp(op, a, b, c); this.eiEnsure(); const j = pageCall('ei', this.cstr(a), undefined, 30000); let o;
    try { o = JSON.parse(j); } catch (e) { o = { t: 6, r: 'ExternalInterface: no answer from the page' }; } if (o.t === 4) o.r = Number(o.r); this.eiRes = o; if (o.t === 6) this.log('[ExternalInterface] script threw: ' + o.r + '\n'); return o.t; }
  eiExpose(k) { postMessage({ type: 'ei-cb', name: k, on: true }); this.log('[ExternalInterface] callback ' + k + ' registered\n'); }
  eiUnexpose(k) { postMessage({ type: 'ei-cb', name: k, on: false }); }
  menuPoll() { if (MENU && Atomics.load(MENU, 0) === 1 && Atomics.compareExchange(MENU, 0, 1, 0) === 1) { say('[menu] done ' + MENU[1] + ' ' + MENU[2] + '\n'); this.EX.rt_ppb_menu_done(MENU[1], MENU[2]); } }
  flashMenuShow(tree) { postMessage({ type: 'menu', tree }); }   // no DOM/FlashContextMenu in the worker: the page shows the menu (pp_t_host.js flashMenu) and answers {type:'menu-done'}
  netNavigate(q) { this.log('[navigate] ' + q.method + ' ' + q.url + ' -> ' + q.target + '\n'); postMessage({ type: 'nav', q: { ...q, url: this.mapUrl(q.url) } }); }   // no DOM in the worker: the page (pp_t_host.js) opens the window / submits the form
  async load() { await super.load(); const ex = this.EX, W = {};
    for (const n of ['malloc', 'free', 'rt_libc_init', 'rt_ppb_doc_loader', 'rt_ppb_view', 'rt_ppb_input_new', 'rt_ppb_trace', 'rt_ppb_get_fn', 'rt_ppb_invoke', 'rt_ppb_names', 'rt_ppb_names_ver', 'rt_ppb_set_cands', 'rt_lc_in', 'rt_ppb_menu_done']) if (ex[n]) W[n] = withBaton(ex[n]);
    W.rt_set_jspi = S ? ex.rt_set_jspi : () => {};   // threads=0: stay in libc_shim's non-JSPI mode
    this.EX = new Proxy({}, { get: (_, k) => (k in W ? W[k] : ex[k]) }); }
}
let CLKOFF = null;   // CLOCK_REALTIME offset must be identical in every worker (player.js computes it lazily per player = per worker: timedwait deadlines then differed by hundreds of ms)
const common = { log: (s) => { if (!/mmap addr|PPB_GetInterface/.test(s)) say(s); }, elfName: 'pp.elf', jsonName: 'pp.json', wmode: 'direct' };
let player = null, init = null;
async function poolMain() {   // pooled worker: instantiate the shared module, then run Flash threads on request
  const pl = new ThreadPlayer(null, { ...common, memory: init.memory }); pl.wasmModule = init.module; pl.clkOff = CLKOFF; pl.noInit = true; pl.base = init.base || '/assets/'; await pl.load(); if (JL && self.NJit) { pl.jit = new self.NJit(pl); pl.jit.reserve(); }
  let own = 0;   // every wasm instance starts with the same __stack_pointer; frames below SET_SP (rt_thread_main's own) would collide between workers, so each pool worker gets a private C stack
  const rtm = withBaton((i) => { if (!own) own = pl.EX.malloc(262144); pl.EX.__stack_pointer.value = own + 262144 - 64; return pl.EX.rt_thread_main(i); }); postMessage({ type: 'pool-ready', role: ROLE });
  for (;;) { if (!Atomics.load(S, JOB + ROLE)) { const w = Atomics.waitAsync(S, JOB + ROLE, 0); if (w.async) await w.value; }   // idle workers keep their event loop (no parked-forever isolates)
    const idx = S[JOB + ROLE] - 1; S[JOB + ROLE] = 0;
    try { rtm(idx); } catch (e) { say('[thread ' + idx + '] trapped: ' + e.message + '\n'); } S[160 + ROLE] = 0; }
}
onmessage = async (ev) => {
  const m = ev.data;
  if (m.type === 'init') { init = m; ROLE = m.role; CLKOFF = m.clkOff;
    if (m.origin) { const pn = performance.now.bind(performance), off = performance.timeOrigin - m.origin; performance.now = () => pn() + off; } if (m.menu) MENU = new Int32Array(m.menu); if (m.prof) PB = new Int32Array(m.prof); if (m.jit) { JL = new Int32Array(m.jit); JB = new Uint8Array(m.jit); } if (NTHREADS > 0) S = new Int32Array(m.sync); if (ROLE > 0) poolMain().catch((e) => say('pool ' + ROLE + ' failed: ' + e.message + '\n')); }
    // performance.now() has a per-worker time origin: CLOCK_MONOTONIC deadlines computed in one worker were off by hundreds of ms in another (Flash's timer thread then slept ~700 ms per frame: perf.swf 3.5 fps, Session 33)
  else if (m.type === 'start') {
    const canvas = m.canvas; canvas.dataset = {};   // PepperPlayer writes canvas.dataset.*
    try {
      player = new ThreadPlayer(canvas, { ...common, memory: init.memory }); player.clkOff = CLKOFF; player.wasmModule = init.module; if (init.base) player.base = init.base; player.onTrace = (t) => say('[trace] ' + t + '\n'); player.params = m.params || {}; player.swfBase = m.swfBase || ''; player.view = m.view || null; player.eiElement = { id: m.eiId }; player.fitCss = true; if (player.attach) player.attach();
      postMessage({ type: 'info', had: HAD, offered: HAD0, shared: player.memory.buffer instanceof SharedArrayBuffer, isolated: self.crossOriginIsolated, threads: NTHREADS });
      await player.load(); await player.startPP(new Uint8Array(m.swf), m.name); say('started\n');
    } catch (e) { say('ERR ' + e.message + ' ' + (e.stack || '').split('\n').slice(0, 8).join(' | ') + '\n'); }
    postMessage({ type: 'started' });
  } else if (m.type === 'ei-call') {
    let o; try { if (!player) throw new Error('player not started'); o = { type: 'ei-ret', id: m.id, v: player.callExternal(m.name, m.args) }; postMessage(o); } catch (e) { postMessage({ type: 'ei-ret', id: m.id, err: String(e && e.message || e) }); }
  } else if (m.type === 'menu-done') { if (player) player.menuPoll();
  } else if (m.type === 'pause') { if (player) player.pause(); } else if (m.type === 'resume') { if (player) player.resume();
  } else if (m.type === 'bye') { if (player && player.lcPostFn) player.lcPostFn({ t: 'bye' });
  } else if (m.type === 'view') { if (player && player.view) player.setView(m.w, m.h, m.dpr);
  } else if (m.type === 'ev') { if (player && player.evq) player.evq.push(m.ev);
  } else if (m.type === 'probe') {
    let px = null; try { const g = player.gl, a = new Uint8Array(4); g.readPixels(m.x ?? (player.canvas.width >> 1), player.canvas.height - 1 - (m.y ?? (player.canvas.height >> 1)), 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); px = Array.from(a); } catch (e) { }
    postMessage({ type: 'probe', nev: player && player.nev, ring: PB && Array.from(PB.subarray(8, 8 + Atomics.load(PB, 0))), prof: PROF, swapT: player && player.swapT && player.swapT.map(Math.round), px, frames: player && player.frames, marks: player && player.marks, glCalls: player && player.glCalls, stats: self.__st, gl: self.__gl, jit: player && player.jit && { stats: player.jit.stats, syncMs: player.jit.syncMs, syncN: player.jit.syncN, fn: player.jit.fn.size, log: JL && JL[0] }, holdMs: S && Array.from({ length: NTHREADS + 1 }, (_, r) => Math.round(S[170 + r] / 1000)), acqs: S && Array.from({ length: NTHREADS + 1 }, (_, r) => S[190 + r]) });
  }
};
