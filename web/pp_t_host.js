// Page side of the threads (no-JSPI) build: creates shared memory + workers, forwards input/audio/localStorage (docs/NOTES.md Sessions 29, 33). Used by web/pp_t.html and site/index.html.
// Per-instance state lives in the object startThreaded() returns (several players per page, web/flashwasm.js); window.ppt mirrors the most recently started one (pp_t.html / pptest_t.js).
window.ppt = { info: null, started: false, last: null, logs: [], ready: 0, probe() { return Promise.reject(new Error('no threaded player started')); } };
// Session 56: compile flash.wasm in a short-lived worker and terminate it. Compiled on the (idle) page thread, the streaming compile left a
// ~173 MB copy of the code section as garbage that the page isolate never collected (renderer ~1.05 GB vs ~0.7 GB); the module itself survives.
const compileInWorker = (url) => new Promise((res, rej) => { const src = 'onmessage = async (e) => { try { postMessage(await WebAssembly.compileStreaming(fetch(e.data))); } catch (x) { postMessage(String(x && x.message || x)); } };';
  const bu = URL.createObjectURL(new Blob([src], { type: 'text/javascript' })), w = new Worker(bu); URL.revokeObjectURL(bu);
  w.onmessage = (e) => { w.terminate(); if (e.data instanceof WebAssembly.Module) res(e.data); else rej(new Error('compile failed: ' + e.data)); }; w.onerror = (e) => { w.terminate(); rej(new Error('compile worker: ' + (e.message || 'error'))); };
  w.postMessage(new URL(url, location.href).href); });
const lsReply = (rb, str) => { const R = new Int32Array(rb, 0, 2), d = str === null ? null : new TextEncoder().encode(str); if (d && d.length > rb.byteLength - 8) { R[1] = -1; } else if (d) { new Uint8Array(rb, 8).set(d); R[1] = d.length; } else R[1] = -1; Atomics.store(R, 0, 1); Atomics.notify(R, 0); };
// ExternalInterface ExecuteScript from the worker (Session 52): eval in the page's global scope, answer JSON {t,r} with t = PP_Var-ish type code of pp.js eiOp (0 undefined, 1 null, 2 bool, 3 int, 4 double (r as string), 5 string, 6 exception)
const eiRun = (script) => { let r, t = 0; try { r = (0, eval)(script); } catch (e) { r = String(e && e.message || e); t = 6; }
  if (t !== 6) { if (r === undefined) t = 0; else if (r === null) t = 1; else if (typeof r === 'boolean') { t = 2; r = r ? 1 : 0; } else if (typeof r === 'number') { if (Number.isInteger(r) && Math.abs(r) < 2147483648) t = 3; else { t = 4; r = String(r); } } else if (typeof r === 'string') t = 5; else t = 0; }
  return JSON.stringify({ t, r: t === 0 || t === 1 ? null : r }); };
const lsOp = (m) => { let r = null; try { const LS = localStorage; if (m.op === 'keys') { const a = []; for (let i = 0; i < LS.length; i++) { const k = LS.key(i); if (k.startsWith('ppvfs:')) a.push(k); } r = JSON.stringify(a); } else if (m.op === 'get') r = LS.getItem(m.k); else if (m.op === 'set') { LS.setItem(m.k, m.v); r = ''; } else if (m.op === 'del') { LS.removeItem(m.k); r = ''; } else if (m.op === 'ei') r = eiRun(m.k); } catch (e) { } lsReply(m.rb, r); };
const A = { ctx: null, gain: null, vol: 1, next: 0 };   // gain: master volume node (element `volume`, I.setVolume)
const audio = (m) => {
  if (!A.ctx) { try { A.ctx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: m.rate }); } catch (e) { return; } const rs = () => { if (A.ctx.state === 'suspended') A.ctx.resume(); }; ['pointerdown', 'keydown', 'click'].forEach((n) => window.addEventListener(n, rs)); rs(); }
  if (!A.gain) { A.gain = A.ctx.createGain(); A.gain.gain.value = A.vol; A.gain.connect(A.ctx.destination); }
  const ctx = A.ctx, i16 = new Int16Array(m.pcm), buf = ctx.createBuffer(m.ch, m.frames, m.rate);
  for (let c = 0; c < m.ch; c++) { const d = buf.getChannelData(c); for (let i = 0; i < m.frames; i++) d[i] = i16[i * m.ch + c] / 32768; }
  const src = ctx.createBufferSource(); src.buffer = buf; src.connect(A.gain); const t = Math.max(ctx.currentTime + 0.02, A.next); src.start(t); A.next = t + m.frames / m.rate; };
// input: same DOM->PP_InputEvent mapping as PepperPlayer.attach() (web/pp.js), incl. pointer-capture drag-out, the Win7 context menu (web/ctxmenu.js) and cursors (posted by the worker); events go to the worker queue
const attachInput = (c, I) => { const snd = (ev) => I.host.postMessage({ type: 'ev', ev }); c.tabIndex = 0; I.quality = 'high';
  const mods = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0) | (e.buttons & 1 ? 64 : 0) | (e.buttons & 4 ? 128 : 0) | (e.buttons & 2 ? 256 : 0);
  const pos = (e) => { const r = c.getBoundingClientRect(), v = I.view || { w: c.width, h: c.height }; return [Math.floor((e.clientX - r.left) * v.w / r.width), Math.floor((e.clientY - r.top) * v.h / r.height)]; };
  const btn = (e) => [0, 1, 2][e.button] ?? 0;
  const mouse = (type) => (e) => { const [x, y] = pos(e); snd([type, mods(e), btn(e), x, y, type <= 1 ? (e.detail || 1) : 0, 0, null]); e.preventDefault(); };
  I.heldBtn = 0;   // drag capture (as pp.js): the mousemove/mouseup of a held button keep coming to the canvas outside it; coordinates are not clamped
  c.addEventListener('pointerdown', (e) => { if (e.pointerType === 'mouse') { I.heldBtn |= 1 << e.button; try { c.setPointerCapture(e.pointerId); } catch (_) {} } });
  const rel = (e) => { if (e.pointerType === 'mouse') { I.heldBtn &= ~(1 << e.button); try { c.releasePointerCapture(e.pointerId); } catch (_) {} } };
  c.addEventListener('pointerup', rel); c.addEventListener('pointercancel', rel);
  window.addEventListener('mouseup', (e) => { if (e.composedPath()[0] !== c && I.heldBtn & (1 << e.button)) { I.heldBtn &= ~(1 << e.button); mouse(1)(e); } }, true);
  c.addEventListener('mousedown', (e) => { c.focus(); mouse(0)(e); }); c.addEventListener('mouseup', (e) => { I.heldBtn &= ~(1 << e.button); mouse(1)(e); }); c.addEventListener('mousemove', mouse(2));
  c.addEventListener('mouseenter', mouse(3)); c.addEventListener('mouseleave', mouse(4));
  // Flash's own menu (Session 52, like pp.js): the CONTEXTMENU input event (type 10) makes Flash call PPB_Flash_Menu Show; the worker posts {type:'menu', tree}, the pick goes back as {type:'menu-done'}. I.defaultMenu = true: host menu after 1.5 s if Flash showed none.
  c.addEventListener('contextmenu', (e) => { e.preventDefault(); e.stopPropagation(); const [x, y] = pos(e); I.menuPos = [e.clientX, e.clientY]; I.flashShown = false; clearTimeout(I.menuT); snd([10, mods(e), 2, x, y, 1, 0, null]);
    if (I.defaultMenu) I.menuT = setTimeout(() => { if (!I.flashShown && window.FlashContextMenu) window.FlashContextMenu.showDefault(I, e.clientX, e.clientY, c); }, 1500); });
  c.addEventListener('wheel', (e) => { const [x, y] = pos(e), k = e.deltaMode === 1 ? 40 : e.deltaMode === 2 ? 400 : 1, sc = (v) => Math.round(-v * k * 1.2);
    snd([5, mods(e), 0, sc(e.deltaX), sc(e.deltaY), e.deltaMode === 2 ? 1 : 0, 0, null]); e.preventDefault(); }, { passive: false });
  const key = (e) => { if (e.type === 'keyup') { snd([8, mods(e), 0, 0, 0, 0, e.keyCode, null]); return; }
    snd([6, mods(e) | (e.repeat ? 32 : 0), 0, 0, 0, 0, e.keyCode, null]);
    if (e.key.length === 1) snd([9, mods(e), 0, 0, 0, 0, e.key.charCodeAt(0), e.key]); else if (e.key === 'Enter') snd([9, mods(e), 0, 0, 0, 0, 13, '\r']);
    e.preventDefault(); };
  c.addEventListener('keydown', key); c.addEventListener('keyup', key);
  c.addEventListener('focus', () => snd('focus1')); c.addEventListener('blur', () => snd('focus0')); };
window.startThreaded = async (o) => {   // o: { canvas, swf: ArrayBuffer, name, worker: 'pp_worker.js', wasm: 'assets/flash.wasm', base: '/assets/' (optional), search: '?threads=8&...', params, swfBase, onlog }
  const P = new URLSearchParams(o.search), N = +(P.get('threads') || 0), search = o.search || '', probes = [], logs = [];
  const I = { host: null, workers: [], info: null, started: false, last: null, logs, ready: 0, audioFrames: 0, quality: 'high', canvas: o.canvas, probe(x, y) { return new Promise((r) => { probes.push(r); I.host.postMessage({ type: 'probe', x, y }); }); },
    audio: A, setVolume(v) { A.vol = Math.max(0, Math.min(1, +v || 0)); if (A.gain) A.gain.gain.value = A.vol; },
    terminate() { for (const w of I.workers) w.terminate(); I.workers.length = 0; } };
  const eiEl = o.eiElement || o.canvas, pend = new Map(); let eiN = 0; if (!eiEl.id) eiEl.id = 'flashwasm-' + Math.random().toString(36).slice(2, 8); I.eiCbs = new Set(); I.eiId = eiEl.id;
  // page -> AS3 (ExternalInterface callbacks registered by the SWF): methods on the element / handle that RETURN A PROMISE (the worker answers {type:'ei-ret'}); the page cannot block on the worker (no Atomics.wait on the main thread)
  I.pause = () => { I.host.postMessage({ type: 'pause' }); if (A.ctx && A.ctx.suspend) A.ctx.suspend(); }; I.resume = () => { I.host.postMessage({ type: 'resume' }); if (A.ctx && A.ctx.resume) A.ctx.resume(); };
  I.callExternal = (name, args) => new Promise((res, rej) => { const id = ++eiN; pend.set(id, { res, rej }); I.host.postMessage({ type: 'ei-call', id, name, args: [...(args || [])] }); });
  const eiCb = (m) => { if (m.on) { I.eiCbs.add(m.name); if (!(m.name in eiEl) || (eiEl.eiOwn && eiEl.eiOwn.has(m.name))) { (eiEl.eiOwn = eiEl.eiOwn || new Set()).add(m.name); eiEl[m.name] = (...a) => I.callExternal(m.name, a); } eiEl.dispatchEvent && eiEl.dispatchEvent(new CustomEvent('flashwasm-callback', { detail: { name: m.name } })); }
    else { I.eiCbs.delete(m.name); if (eiEl.eiOwn && eiEl.eiOwn.has(m.name)) { eiEl.eiOwn.delete(m.name); delete eiEl[m.name]; } } };
  const flashMenu = (m) => { I.flashShown = true; clearTimeout(I.menuT); const FM = window.FlashContextMenu, [cx, cy] = I.menuPos || [0, 0], done = (ok, id) => { I.menuPos = null; Atomics.store(menuCell, 1, ok); Atomics.store(menuCell, 2, id); Atomics.store(menuCell, 0, 1); Atomics.notify(menuCell, 0); I.host.postMessage({ type: 'menu-done' }); };   // cell: read by the worker inside its nested menu loop (host_block); the message covers the idle case
    if (!FM) return done(0, 0); FM.showFlash(m.tree, cx, cy, o.canvas).then((it) => done(it ? 1 : 0, it ? it.id : 0)); };
  const navigate = (q) => {   // navigateToURL from the Flash worker (no DOM there): same behaviour as PepperPlayer.netNavigate (pp.js)
    const tgt = ['_self', '_top', '_parent'].includes(q.target) ? '_self' : q.target || '_blank';
    try { if (q.method !== 'POST' && !q.body) { window.open(q.url, tgt); return; }
      const f = document.createElement('form'); f.method = 'POST'; f.action = q.url; f.target = tgt; f.style.display = 'none'; const ct = (q.headers.find((h) => /^content-type$/i.test(h[0])) || ['', ''])[1];
      if (q.body && (!ct || /x-www-form-urlencoded/i.test(ct))) for (const [k, v] of new URLSearchParams(new TextDecoder().decode(q.body))) { const i = document.createElement('input'); i.type = 'hidden'; i.name = k; i.value = v; f.appendChild(i); }
      document.body.appendChild(f); f.submit(); f.remove(); } catch (e) { console.log('[navigate] failed: ' + e.message); } };
  const onmsg = (e) => { const m = e.data; if (m.type === 'audio') { I.audioFrames += m.frames; audio(m); } else if (m.type === 'ls') lsOp(m); else if (m.type === 'ei-cb') eiCb(m); else if (m.type === 'menu') flashMenu(m); else if (m.type === 'ei-ret') { const p = pend.get(m.id); pend.delete(m.id); if (p) m.err ? p.rej(new Error(m.err)) : p.res(m.v); } else if (m.type === 'nav') navigate(m.q); else if (m.type === 'info') I.info = m; else if (m.type === 'started') { I.started = true; if (o.onstarted) o.onstarted(); }
    else if (m.type === 'log') { logs.push(m.s); if (o.onlog) o.onlog(m.s); } else if (m.type === 'cursor') o.canvas.style.cursor = m.css; else if (m.type === 'pool-ready') I.ready++; else if (m.type === 'probe') { I.last = m; probes.shift()(m); } };
  const mk = () => { const w = new Worker(o.worker + search); w.onmessage = onmsg; w.onerror = (e) => { const t = 'worker error: ' + e.message + '\n'; logs.push(t); if (o.onlog) o.onlog(t); }; I.workers.push(w); return w; };
  // view (Session 46): CSS px + devicePixelRatio, from o.view or the SWF header; I.setView() (live resize / DPR change) forwards to the worker, which sends DidChangeView
  if (!o.view) { const sz = window.SwfSize ? await SwfSize.parse(new Uint8Array(o.swf)) : null; o.view = { w: sz ? sz.w : 320, h: sz ? sz.h : 240 }; }
  I.view = { w: Math.max(1, Math.round(o.view.w)), h: Math.max(1, Math.round(o.view.h)), dpr: o.view.dpr || window.devicePixelRatio || 1 };
  I.setView = (w, h, dpr) => { const v = I.view; w = Math.max(1, Math.round(w)); h = Math.max(1, Math.round(h)); if (v.w === w && v.h === h && v.dpr === dpr) return; I.view = { w, h, dpr }; I.host.postMessage({ type: 'view', w, h, dpr }); };
  if (!o.fitCss) { o.canvas.style.width = I.view.w + 'px'; o.canvas.style.height = I.view.h + 'px'; }
  I.host = mk(); attachInput(o.canvas, I); window.ppt = I;
  const memory = new WebAssembly.Memory({ initial: +(P.get('mem') || 4096), maximum: +(P.get('maxmem') || 32768), shared: true }), sync = new SharedArrayBuffer(4096), prof = P.has('prof') ? new SharedArrayBuffer(1 << 24) : null, jit = P.get('jit') === '1' ? new SharedArrayBuffer(256 << 20) : null;   // maximum = the link's --max-memory
  const module = await compileInWorker(o.wasm), off = o.canvas.transferControlToOffscreen(), menuCell = new Int32Array(new SharedArrayBuffer(16)), common = { menu: menuCell.buffer, memory, module, sync, prof, jit, base: o.base, origin: performance.timeOrigin, clkOff: Date.UTC(2020, 11, 1) - Date.now() };
  I.host.postMessage({ type: 'init', role: 0, ...common });
  for (let k = 1; k <= N; k++) mk().postMessage({ type: 'init', role: k, ...common });
  addEventListener('pagehide', () => I.host.postMessage({ type: 'bye' })); I.host.postMessage({ type: 'start', eiId: I.eiId, canvas: off, swf: o.swf, name: o.name, params: o.params || {}, swfBase: o.swfBase || '', view: I.view }, [off, o.swf]); return I; };
