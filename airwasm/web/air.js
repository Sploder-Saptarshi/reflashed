// Boots air_player.wasm on this page: WebGL2 on #stage, the SWF from ?swf= packaged as an AIR app bundle, and a
// requestAnimationFrame loop driving the run loop and display link. window.player exposes state for tests.
(async () => {
  const q = new URLSearchParams(location.search), logEl = document.getElementById('log'), canvas = document.getElementById('stage');
  const lines = [];
  const log = (s) => { lines.push(s); if (lines.length > 400) lines.shift(); if (q.get('log') !== '0') logEl.textContent = lines.join('\n'); console.log(s); };
  const player = window.player = { canvas, log: lines, frames: 0, ready: false, error: null };
  try {
    const gl = canvas.getContext('webgl2', { antialias: false, depth: false, stencil: false, alpha: false, preserveDrawingBuffer: q.has('test') });
    if (!gl) throw new Error('WebGL2 is not available');
    player.gl = gl;
    const swfUrl = q.get('swf'), wasmUrl = q.get('wasm') || 'air_player.wasm';
    const [wasm, sigs, extra, swf] = await Promise.all([
      fetch(wasmUrl).then((r) => r.arrayBuffer()), fetch('gles2_sigs.json').then((r) => r.json()), fetch('gl_extra.json').then((r) => r.json()),
      fetch(swfUrl).then((r) => { if (!r.ok) throw new Error('SWF ' + swfUrl + ': HTTP ' + r.status); return r.arrayBuffer(); })]);
    const m2d = document.createElement('canvas').getContext('2d');
    const host = player.host = makeAIRHost({
      gl, canvas, sigs: { ...sigs, ...extra }, makeGLES2, makeAIRGL, log, screen: [canvas.width, canvas.height, 1],
      textWidth: (font, size, s) => { m2d.font = `${size}px ${font || 'sans-serif'}`; return m2d.measureText(s).width; },
      eiTarget: player, flashVars: q.get('flashvars') || '', lcTrace: q.has('lctrace'), trace: q.has('trace'), traceN: +q.get('tracen') || 3, jitTrace: +q.get('jittrace') || 0, vfsTrace: q.has('vfstrace'), verbose: q.has('verbose'),
      openURL: (u) => window.open(u, '_blank'),
      saveFile: (name, b) => { const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([b])); a.download = name; a.click(); },
    });
    const { instance } = await WebAssembly.instantiate(wasm, host.imports);
    host.attach(instance);
    if (q.has('gllog')) host.stats().log = [];
    host.bundle(swfUrl.split('/').pop().split('?')[0], new Uint8Array(swf));
    log('main -> ' + host.boot());
    player.ready = true;
    const loop = () => {
      try { host.frame(); player.frames++; requestAnimationFrame(loop); }
      catch (e) { player.error = e.message; log('stopped: ' + e.message); if (q.get('stack') && e.stack) log(e.stack.split('\n').slice(0, 24).join('\n')); host.lastMessages(); }
    };
    const held = new Set();   // auto-repeat sends no extra downs, as on the desktop player
    addEventListener('keydown', (e) => { if (e.metaKey) return; if (!held.has(e.key) && host.key(true, e.key)) held.add(e.key); if (held.has(e.key)) e.preventDefault(); });
    addEventListener('keyup', (e) => { if (held.delete(e.key)) { host.key(false, e.key); e.preventDefault(); } });
    addEventListener('blur', () => { for (const k of held) host.key(false, k); held.clear(); });
    requestAnimationFrame(loop);
  } catch (e) { player.error = e.message; log('error: ' + e.message + '\n' + (e.stack || '')); }
})();
