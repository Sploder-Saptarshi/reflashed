// Boots air_player.wasm on this page: WebGL2 on #stage, the SWF from ?swf= packaged as an AIR app bundle, and a
// requestAnimationFrame loop driving the run loop and display link. window.player exposes state for tests.
(async () => {
  const q = new URLSearchParams(location.search), logEl = document.getElementById('log'), canvas = document.getElementById('stage');
  const lines = [];
  const log = (s) => { lines.push(s); if (lines.length > 400) lines.shift(); if (q.get('log') !== '0') logEl.textContent = lines.join('\n'); console.log(s); };
  if (new URLSearchParams(location.search).get('stack')) Error.stackTraceLimit = 200;
  const player = window.player = { canvas, log: lines, frames: 0, busyMs: 0, ready: false, error: null };
  try {
    const gl = canvas.getContext('webgl2', { antialias: false, depth: false, stencil: false, alpha: false, preserveDrawingBuffer: q.has('test') });
    if (!gl) throw new Error('WebGL2 is not available');
    player.gl = gl;
    const swfUrl = q.get('swf'), wasmUrl = q.get('wasm') || 'air_player.wasm';
    const [wasm, sigs, extra, swf] = await Promise.all([
      fetch(wasmUrl).then((r) => r.arrayBuffer()), fetch('gles2_sigs.json').then((r) => r.json()), fetch('gl_extra.json').then((r) => r.json()),
      fetch(swfUrl).then((r) => { if (!r.ok) throw new Error('SWF ' + swfUrl + ': HTTP ' + r.status); return r.arrayBuffer(); })]);
    // the stage's size on the page: ?size=WxH, ?fit=1 (the window), or the SWF's own stage size, as an <embed> would be;
    // the drawing buffer is that times devicePixelRatio and the player sees it as an iOS screen of that size and scale
    const dpr = q.has('dpr') ? +q.get('dpr') : (window.devicePixelRatio || 1);
    const head = await SwfSize.parse(new Uint8Array(swf)), sz = (q.get('size') || '').split('x').map(Number);
    const cssSize = () => q.has('fit') ? [innerWidth, innerHeight] : sz[0] > 0 && sz[1] > 0 ? sz : head && head.w > 0 ? [head.w, head.h] : [1024, 768];
    // (the drawing buffer is set only at the start: after that the player reallocates its drawable for the new size,
    // and setting canvas.width here would clear what is on screen until the next frame is drawn)
    let placed = false;
    const place = () => { const [w, h] = cssSize(); canvas.style.width = w + 'px'; canvas.style.height = h + 'px'; if (!placed) { canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr); placed = true; } return [w, h, dpr]; };
    const screen0 = place();
    player.dpr = dpr;
    const m2d = document.createElement('canvas').getContext('2d');
    // device fonts: the player reads TrueType tables (CGFontCopyTableForTag) by family or PostScript name; the page
    // has no access to the system's font files, so each name maps to one of the Liberation fonts in fonts/ (SIL OFL,
    // the metrics of Arial, Times New Roman and Courier New), loaded on first use (a synchronous request: the player
    // asks in the middle of laying out text)
    const fontCache = new Map(), fontFiles = new Map();
    const fontTables = (name) => {
      if (fontCache.has(name)) return fontCache.get(name);
      const n = name.toLowerCase(), bold = /bold|black|heavy|semibold|demi/.test(n), italic = /italic|oblique/.test(n);
      const fam = /courier|mono|typewriter|consol|menlo|monaco|lucida console/.test(n) ? 'Mono' : (/times|serif|georgia|garamond|palatino|cambria|book|roman/.test(n) && !/sans/.test(n)) ? 'Serif' : 'Sans';
      const file = `fonts/Liberation${fam}-${bold && italic ? 'BoldItalic' : bold ? 'Bold' : italic ? 'Italic' : 'Regular'}.ttf`;
      let t = fontFiles.get(file);
      if (!t) {
        t = new Map();
        try {
          const r = new XMLHttpRequest(); r.open('GET', file, false); r.overrideMimeType('text/plain; charset=x-user-defined'); r.send();
          if (r.status === 200) {
            const s = r.responseText, b = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i) & 255;
            const d = new DataView(b.buffer), num = d.getUint16(4);
            for (let i = 0; i < num; i++) { const e = 12 + i * 16, off = d.getUint32(e + 8), len = d.getUint32(e + 12); t.set(d.getUint32(e), b.subarray(off, off + len)); }
          }
        } catch (e) { log('font ' + file + ': ' + e.message); }
        fontFiles.set(file, t);
      }
      if (q.has('fontlog')) log(`font ${name} -> ${file}`);
      fontCache.set(name, t); return t;
    };
    const host = player.host = makeAIRHost({
      gl, canvas, sigs: { ...sigs, ...extra }, makeGLES2, makeAIRGL, log, screen: screen0,
      fetchSync: (rel) => {   // a file next to the SWF that the movie loads by a relative URL (bytes, or null on 404)
        try {
          const r = new XMLHttpRequest(); r.open('GET', new URL(rel, new URL(swfUrl, location.href)).href, false); r.overrideMimeType('text/plain; charset=x-user-defined'); r.send();
          if (r.status !== 200) return null;
          const t = r.responseText, b = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) b[i] = t.charCodeAt(i) & 255; return b;
        } catch (e) { return null; }
      },
      fontTables, textWidth: (font, size, s) => { m2d.font = `${size}px ${font || 'sans-serif'}`; return m2d.measureText(s).width; },
      eiTarget: player, flashVars: q.get('flashvars') || '', lcTrace: q.has('lctrace'), trace: q.has('trace'), traceN: +q.get('tracen') || 3, jitTrace: +q.get('jittrace') || 0, jit: q.get('jit') !== '0', vfsTrace: q.has('vfstrace'), verbose: q.has('verbose'),
      openURL: (u) => window.open(u, '_blank'),
      store: q.has('nostore') ? null : (() => { try { return window.localStorage; } catch (e) { return null; } })(),
      storeKey: new URL(swfUrl, location.href).href.split(/[?#]/)[0],
      storeLimit: () => (window.FlashSettings ? window.FlashSettings.limitBytes() : -1),
      privacy: () => (window.FlashSettings ? window.FlashSettings.get().privacy : 'ask'),
      saveFile: (name, b) => { const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([b])); a.download = name; a.click(); },
    });
    const { instance } = await WebAssembly.instantiate(wasm, host.imports);
    host.attach(instance);
    if (q.has('gllog')) host.stats().log = [];
    host.bundle(swfUrl.split('/').pop().split('?')[0], new Uint8Array(swf));
    log('main -> ' + host.boot());
    player.ready = true;
    const loop = () => {
      try { const t = performance.now(); host.frame(); player.busyMs += performance.now() - t; player.frames++; requestAnimationFrame(loop); }
      catch (e) { player.error = e.message; log('stopped: ' + e.message); if (q.get('stack') && e.stack) log(e.stack.split('\n').slice(0, +q.get('stack') > 1 ? +q.get('stack') : 24).join('\n')); host.lastMessages(); }
    };
    const held = new Set();   // auto-repeat sends no extra downs, as on the desktop player
    addEventListener('keydown', (e) => { if (e.metaKey) return; if (!held.has(e.key) && host.key(true, e.key)) held.add(e.key); if (held.has(e.key)) e.preventDefault(); });
    addEventListener('keyup', (e) => { if (held.delete(e.key)) { host.key(false, e.key); e.preventDefault(); } });
    addEventListener('blur', () => { for (const k of held) host.key(false, k); held.clear(); });
    // mouse and touch -> canvas drawing-buffer pixels; a touch drives the left button as on AIR for iOS
    // (view coordinates are drawing-buffer pixels: with devicePixelRatio > 1 the app runs at AIR's "high" display
    // resolution, as on a Retina iPad, so the stage gets the full pixel size and draws sharp)
    const pos = (e) => { const r = canvas.getBoundingClientRect(), [w, h] = cssSize(); return [(e.clientX - r.left) * w * dpr / r.width, (e.clientY - r.top) * h * dpr / r.height]; };
    const BTN = { 0: [1, 2], 1: [5, 6], 2: [3, 4] };
    canvas.addEventListener('pointerdown', (e) => {
      const b = BTN[e.button]; if (!b) return; canvas.setPointerCapture(e.pointerId); const [px, py] = pos(e); host.mouse(0, px, py, e.buttons);
      const cx = e.clientX, cy = e.clientY;
      host.mouse(b[0], px, py, e.buttons, e.button === 2 ? (m) => { if (m) showMenu(m, cx, cy); } : undefined); canvas.focus(); e.preventDefault();
    });
    canvas.addEventListener('pointermove', (e) => { const [px, py] = pos(e); host.mouse(0, px, py, e.buttons); });
    canvas.addEventListener('pointerup', (e) => { const b = BTN[e.button]; if (!b) return; const [px, py] = pos(e); host.mouse(b[1], px, py, e.buttons); e.preventDefault(); });
    canvas.addEventListener('contextmenu', (e) => e.preventDefault());
    // the wheel: Flash's delta is in lines, up positive (3 a notch, as on Windows); the page does not scroll under the movie
    let wheelAcc = 0;
    canvas.addEventListener('wheel', (e) => {
      e.preventDefault();
      wheelAcc += e.deltaMode === 1 ? -e.deltaY : e.deltaMode === 2 ? -e.deltaY * 30 : -e.deltaY / 33.3;
      const d = Math.trunc(wheelAcc); if (!d) return; wheelAcc -= d;
      const [px, py] = pos(e); host.mouse(0, px, py, e.buttons); host.mouse(7, px, py, d);
    }, { passive: false });
    // Flash Player's context menu (web/ctxmenu.js draws it): the movie's own items first, then the built-in ones its
    // ContextMenu leaves on (all of them when it has none), then Settings and About. Zoom, Quality, Play, Loop, Rewind,
    // Forward and Back run in the player (plat/extif.c air_player_cmd); a custom item sends the movie its
    // ContextMenuEvent.MENU_ITEM_SELECT.
    const menuState = player.menuState = { zoom: 0, quality: q.get('quality') || 'high' };
    const showMenu = async (m, cx, cy) => {
      const CM = window.FlashContextMenu; if (!CM) return;
      const items = [], bi = m.builtins, st = host.cmd('state'), frames = host.cmd(100 + 24) || 1;   // ScriptThread +96: the root timeline's frame count
      for (const c of m.items) { if (c.separator && items.length) items[items.length - 1].divider = true; items.push({ id: 'item:' + c.index, label: c.caption, enabled: c.enabled }); }
      if (items.length) items[items.length - 1].divider = true;
      const n0 = items.length;
      if (bi & 2) items.push({ id: 'zoomIn', label: 'Zoom In' }, { id: 'zoomOut', label: 'Zoom Out', enabled: menuState.zoom > 0 }, { id: 'showAll', label: 'Show All', enabled: menuState.zoom !== 0, divider: true });
      if (bi & 4) items.push({ id: 'q', label: 'Quality', divider: true, children: ['low', 'medium', 'high'].map((k) => ({ id: 'q:' + k, group: 'q', checked: menuState.quality === k, label: k[0].toUpperCase() + k.slice(1) })) });
      if (frames > 1) {
        if (bi & 8) items.push({ id: 'play', label: 'Play', check: true, checked: st.playing });
        if (bi & 16) items.push({ id: 'loop', label: 'Loop', check: true, checked: st.loop });
        if (items.length > n0 && (bi & 24)) items[items.length - 1].divider = true;
        if (bi & 32) items.push({ id: 'rewind', label: 'Rewind' });
        if (bi & 64) items.push({ id: 'forward', label: 'Forward' }, { id: 'back', label: 'Back' });
        if (bi & 96) items[items.length - 1].divider = true;
      }
      items.push({ id: 'settings', label: 'Settings...' }, { id: 'about', label: 'About Flash WASM (AIR)...' });
      player.menu = items.map((i) => i.id);
      const it = await CM.show(cx, cy, items);
      canvas.dataset.menu = it ? it.id : 'cancel';
      if (!it) return;
      const id = it.id;
      if (id.startsWith('item:')) host.cmd('item', +id.slice(5));
      else if (id.startsWith('q:')) { menuState.quality = id.slice(2); host.cmd('quality', menuState.quality); }
      else if (id === 'zoomIn') { menuState.zoom++; host.cmd('zoomIn'); }
      else if (id === 'zoomOut') { menuState.zoom--; host.cmd('zoomOut'); }
      else if (id === 'showAll') { menuState.zoom = 0; host.cmd('showAll'); }
      else if (id === 'settings') { if (window.FlashSettings) window.FlashSettings.open(player); }
      else if (id === 'about') { if (window.FlashSettings) window.FlashSettings.about(player); else alert('Flash WASM: Adobe AIR 32 runtime with Flash Player 35 AVM1, compiled to WebAssembly.'); }
      else host.cmd(id);
    };
    player.menuAt = (cx, cy, m) => showMenu(m, cx, cy);
    canvas.style.touchAction = 'none'; canvas.tabIndex = 0;
    if (q.has('fit')) addEventListener('resize', () => host.resize(...place()));
    player.resize = (w, h) => { sz[0] = w; sz[1] = h; host.resize(...place()); };   // tests: the element's new CSS size
    requestAnimationFrame(loop);
  } catch (e) { player.error = e.message; log('error: ' + e.message + '\n' + (e.stack || '')); }
})();
