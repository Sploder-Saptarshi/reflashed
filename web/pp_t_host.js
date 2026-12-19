// Page side of the threads (no-JSPI) build: creates shared memory + workers, forwards input/audio/localStorage (docs/NOTES.md Sessions 29, 33). Used by web/pp_t.html and site/index.html.
const logs = [], probes = []; let host = null;
window.ppt = { info: null, started: false, last: null, logs, ready: 0, probe(x, y) { return new Promise((r) => { probes.push(r); host.postMessage({ type: 'probe', x, y }); }); } };
const lsReply = (rb, str) => { const R = new Int32Array(rb, 0, 2), d = str === null ? null : new TextEncoder().encode(str); if (d && d.length > rb.byteLength - 8) { R[1] = -1; } else if (d) { new Uint8Array(rb, 8).set(d); R[1] = d.length; } else R[1] = -1; Atomics.store(R, 0, 1); Atomics.notify(R, 0); };
const lsOp = (m) => { let r = null; try { const LS = localStorage; if (m.op === 'keys') { const a = []; for (let i = 0; i < LS.length; i++) { const k = LS.key(i); if (k.startsWith('ppvfs:')) a.push(k); } r = JSON.stringify(a); } else if (m.op === 'get') r = LS.getItem(m.k); else if (m.op === 'set') { LS.setItem(m.k, m.v); r = ''; } else if (m.op === 'del') { LS.removeItem(m.k); r = ''; } } catch (e) { } lsReply(m.rb, r); };
const A = { ctx: null, next: 0 };
const audio = (m) => { window.ppt.audioFrames = (window.ppt.audioFrames || 0) + m.frames;
  if (!A.ctx) { try { A.ctx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: m.rate }); } catch (e) { return; } const rs = () => { if (A.ctx.state === 'suspended') A.ctx.resume(); }; ['pointerdown', 'keydown', 'click'].forEach((n) => window.addEventListener(n, rs)); rs(); }
  const ctx = A.ctx, i16 = new Int16Array(m.pcm), buf = ctx.createBuffer(m.ch, m.frames, m.rate);
  for (let c = 0; c < m.ch; c++) { const d = buf.getChannelData(c); for (let i = 0; i < m.frames; i++) d[i] = i16[i * m.ch + c] / 32768; }
  const src = ctx.createBufferSource(); src.buffer = buf; src.connect(ctx.destination); const t = Math.max(ctx.currentTime + 0.02, A.next); src.start(t); A.next = t + m.frames / m.rate; };
const onmsg = (e) => { const m = e.data; if (m.type === 'audio') audio(m); else if (m.type === 'ls') lsOp(m); else if (m.type === 'info') window.ppt.info = m; else if (m.type === 'started') window.ppt.started = true; else if (m.type === 'log') logs.push(m.s); else if (m.type === 'pool-ready') window.ppt.ready++; else if (m.type === 'probe') { window.ppt.last = m; probes.shift()(m); } };
const mk = (o, search) => { const w = new Worker(o.worker + search); w.onmessage = onmsg; w.onerror = (e) => logs.push('worker error: ' + e.message + '\n'); return w; };
// input: same DOM->PP_InputEvent mapping as PepperPlayer.attach() (web/pp.js); the events are posted to the worker, which queues them for tick()
const attachInput = (c) => { const snd = (ev) => host.postMessage({ type: 'ev', ev }); c.tabIndex = 0;
  const mods = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0) | (e.buttons & 1 ? 64 : 0) | (e.buttons & 4 ? 128 : 0) | (e.buttons & 2 ? 256 : 0);
  const pos = (e) => { const r = c.getBoundingClientRect(); return [Math.floor((e.clientX - r.left) * c.width / r.width), Math.floor((e.clientY - r.top) * c.height / r.height)]; };
  const btn = (e) => [0, 1, 2][e.button] ?? 0;
  const mouse = (type) => (e) => { const [x, y] = pos(e); snd([type, mods(e), btn(e), x, y, type <= 1 ? (e.detail || 1) : 0, 0, null]); e.preventDefault(); };
  c.addEventListener('mousedown', (e) => { c.focus(); mouse(0)(e); }); c.addEventListener('mouseup', mouse(1)); c.addEventListener('mousemove', mouse(2));
  c.addEventListener('mouseenter', mouse(3)); c.addEventListener('mouseleave', mouse(4)); c.addEventListener('contextmenu', (e) => e.preventDefault());
  c.addEventListener('wheel', (e) => { const [x, y] = pos(e), k = e.deltaMode === 1 ? 40 : e.deltaMode === 2 ? 400 : 1, sc = (v) => Math.round(-v * k * 1.2);
    snd([5, mods(e), 0, sc(e.deltaX), sc(e.deltaY), e.deltaMode === 2 ? 1 : 0, 0, null]); e.preventDefault(); }, { passive: false });
  const key = (e) => { if (e.type === 'keyup') { snd([8, mods(e), 0, 0, 0, 0, e.keyCode, null]); return; }
    snd([6, mods(e) | (e.repeat ? 32 : 0), 0, 0, 0, 0, e.keyCode, null]);
    if (e.key.length === 1) snd([9, mods(e), 0, 0, 0, 0, e.key.charCodeAt(0), e.key]); else if (e.key === 'Enter') snd([9, mods(e), 0, 0, 0, 0, 13, '\r']);
    e.preventDefault(); };
  c.addEventListener('keydown', key); c.addEventListener('keyup', key);
  c.addEventListener('focus', () => snd('focus1')); c.addEventListener('blur', () => snd('focus0')); };
window.startThreaded = async (o) => {   // o: { canvas, swf: ArrayBuffer, name, worker: 'pp_worker.js', wasm: 'assets/flash.wasm', base: '/assets/' (optional), search: '?threads=8&...' }
  const P = new URLSearchParams(o.search), N = +(P.get('threads') || 0), search = o.search || '';
  host = mk(o, search); attachInput(o.canvas);
  const memory = new WebAssembly.Memory({ initial: +(P.get('mem') || 4096), maximum: +(P.get('maxmem') || 32768), shared: true }), sync = new SharedArrayBuffer(4096), prof = P.has('prof') ? new SharedArrayBuffer(1 << 24) : null, jit = P.get('jit') === '1' ? new SharedArrayBuffer(256 << 20) : null;   // maximum = the link's --max-memory
  const module = await WebAssembly.compileStreaming(fetch(o.wasm)), off = o.canvas.transferControlToOffscreen(), common = { memory, module, sync, prof, jit, base: o.base, origin: performance.timeOrigin, clkOff: Date.UTC(2020, 11, 1) - Date.now() };
  host.postMessage({ type: 'init', role: 0, ...common });
  for (let k = 1; k <= N; k++) mk(o, search).postMessage({ type: 'init', role: k, ...common });
  host.postMessage({ type: 'start', canvas: off, swf: o.swf, name: o.name }, [off, o.swf]); };
