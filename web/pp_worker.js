// "Real threads" (no-JSPI) variant of the PPAPI player, stage 1 (docs/NOTES.md Session 29): the whole Flash main thread runs in this dedicated Worker
// on a SHARED WebAssembly.Memory, drawing to an OffscreenCanvas (WebGL2). No WebAssembly.Suspending/promising: blocking = Atomics.wait, host_fetch = sync XHR,
// host_jit = unsupported. libc_shim runs in its non-JSPI mode (rt_set_jspi never called). Opt-in: web/pp_t.html + web/pptest_t.js; the JSPI build is untouched.
'use strict';
const HAD0 = { suspending: typeof WebAssembly.Suspending, promising: typeof WebAssembly.promising };   // what the browser offered (Chromium 158 ignores --js-flags=--no-experimental-wasm-jspi)
if (!/[?&]keepjspi/.test(location.search)) { delete WebAssembly.Suspending; delete WebAssembly.promising; }   // emulate a browser without JSPI (Safari): the worker code below must not need them
const HAD = { suspending: typeof WebAssembly.Suspending, promising: typeof WebAssembly.promising };   // evidence: both must be 'undefined' when run with --no-experimental-wasm-jspi
if (!WebAssembly.Suspending) WebAssembly.Suspending = class { constructor(f) { return f; } };   // lets PepperPlayer.envOverrides() be reused; the blocking imports are replaced below
if (!WebAssembly.promising) WebAssembly.promising = (f) => async (...a) => f(...a);
// TextDecoder.decode / crypto.getRandomValues reject views on a SharedArrayBuffer: copy first
const _dec = TextDecoder.prototype.decode; TextDecoder.prototype.decode = function (v, o) { if (v && v.buffer instanceof SharedArrayBuffer) v = new Uint8Array(v).slice(); return _dec.call(this, v, o); };
const _grv = crypto.getRandomValues.bind(crypto); crypto.getRandomValues = (a) => { if (a.buffer instanceof SharedArrayBuffer) { const t = new Uint8Array(a.byteLength); _grv(t); new Uint8Array(a.buffer, a.byteOffset, a.byteLength).set(t); return a; } return _grv(a); };
self.window = self;   // player.js/pp.js assign window.FlashPlayer
importScripts('gles2.js', 'player.js', 'pp.js');
class ThreadPlayer extends PepperPlayer {
  constructor(canvas, opts) { super(canvas, opts); this.memory = new WebAssembly.Memory({ initial: 4096, maximum: 16384, shared: true }); }   // 256 MB, max 1 GB (must match the link's --max-memory)
  envOverrides() {
    const e = super.envOverrides(), cell = new Int32Array(new SharedArrayBuffer(4)), self = this;
    e.host_block = (key, ms) => { Atomics.wait(cell, 0, 0, ms < 0 ? Infinity : ms); return 110; };   // Atomics.wait instead of a JSPI suspend (a real thread would wait on a shared futex word; stage 1 has one thread, so this is a plain sleep)
    e.host_wake = () => {};
    e.host_jit = () => 0; e.host_jit_prot = () => 0;
    e.host_spawn = (idx) => { throw new Error('host_spawn(' + idx + '): worker threads not implemented (stage 2)'); };
    e.host_fetch = (urlp, outp) => { try { let u = self.cstr(urlp); const sw = new URL(new URLSearchParams(location.search).get('swf') || '', location.href); if (u.startsWith('http://localhost/')) u = new URL(u.slice(17), sw).href;
      const x = new XMLHttpRequest(); x.open('GET', u, false); x.responseType = 'arraybuffer'; x.send(); if (x.status !== 200) return -(x.status || 1);   // synchronous XHR is allowed in workers
      const b = new Uint8Array(x.response), p = self.EX.malloc(b.length + 1); self.u8().set(b, p); const d = self.dv(); d.setUint32(outp, p, true); d.setUint32(outp + 4, b.length, true); return b.length; } catch (er) { return -1; } };
    return e;
  }
  async load() { await super.load(); const ex = this.EX; this.EX = Object.assign({}, ex, { rt_set_jspi: () => {} }); }   // stay in libc_shim's non-JSPI mode
}
const logs = []; let player = null;
onmessage = async (ev) => {
  const m = ev.data;
  if (m.type === 'start') {
    const canvas = m.canvas; canvas.dataset = {};   // PepperPlayer writes canvas.dataset.*
    try {
      player = new ThreadPlayer(canvas, { log: (s) => { if (!/mmap addr|PPB_GetInterface/.test(s)) logs.push(s); }, elfName: 'pp.elf', jsonName: 'pp.json', wmode: 'direct' });
      player.onTrace = (t) => logs.push('[trace] ' + t + '\n');
      postMessage({ type: 'info', had: HAD, offered: HAD0, shared: player.memory.buffer instanceof SharedArrayBuffer, isolated: self.crossOriginIsolated });
      await player.load(); await player.startPP(new Uint8Array(m.swf), m.name); logs.push('started\n');
    } catch (e) { logs.push('ERR ' + e.message + ' ' + (e.stack || '').split('\n').slice(0, 8).join(' | ') + '\n'); }
    postMessage({ type: 'started' });
  } else if (m.type === 'probe') {
    let px = null; try { const g = player.gl, a = new Uint8Array(4); g.readPixels(160, 120, 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); px = Array.from(a); } catch (e) { }
    postMessage({ type: 'probe', px, frames: player && player.frames, marks: player && player.marks, log: logs.join('').slice(-3000), glCalls: player && player.glCalls });
  }
};
