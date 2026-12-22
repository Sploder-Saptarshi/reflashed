// The test page: boots air_player.wasm (airplayer.js) on #stage with the SWF from ?swf=. window.player exposes
// state for the test harnesses (airtest.js, aircorpus.js). Query: swf, wasm, size=WxH, fit, dpr, flashvars, quality,
// jit=0, hwvideo=0|any (H.264: never, or on whatever decoder the browser has), test (preserveDrawingBuffer), log=0, stack[=N], trace, tracen, jittrace, lctrace, vfstrace, astrace (trace() output), verbose, fontlog,
// gllog, nostore, glerrors (airgl.js)
(async () => {
  const q = new URLSearchParams(location.search), logEl = document.getElementById('log'), canvas = document.getElementById('stage');
  const lines = [];
  const log = (s) => { lines.push(s); if (lines.length > 400) lines.shift(); if (q.get('log') !== '0') logEl.textContent = lines.join('\n'); console.log(s); };
  if (q.get('stack')) Error.stackTraceLimit = 200;
  const player = window.player = { canvas, log: lines, frames: 0, busyMs: 0, ready: false, error: null };
  try {
    const swfUrl = new URL(q.get('swf'), location.href).href, wasmUrl = q.get('wasm') || 'air_player.wasm';
    const [wasm, sigs, extra, swf] = await Promise.all([
      fetch(wasmUrl).then((r) => r.arrayBuffer()), fetch('gles2_sigs.json').then((r) => r.json()), fetch('gl_extra.json').then((r) => r.json()),
      fetch(swfUrl).then((r) => { if (!r.ok) throw new Error('SWF ' + swfUrl + ': HTTP ' + r.status); return r.arrayBuffer(); })]);
    // the stage's size on the page: ?size=WxH, ?fit=1 (the window), or the SWF's own stage size, as an <embed> would be
    const head = await SwfSize.parse(new Uint8Array(swf)), sz = (q.get('size') || '').split('x').map(Number);
    const size = () => q.has('fit') ? [innerWidth, innerHeight] : sz[0] > 0 && sz[1] > 0 ? sz : head && head.w > 0 ? [head.w, head.h] : [1024, 768];
    await AIRPlayer.start(canvas, {
      player, swf, swfUrl, wasm, sigs: { ...sigs, ...extra }, assets: location.href, size, dpr: q.has('dpr') ? +q.get('dpr') : undefined, log,
      flashVars: q.get('flashvars') || '', quality: q.get('quality') || undefined, jit: q.get('jit') !== '0', hwVideo: q.get('hwvideo') === '0' ? false : q.get('hwvideo') || true, test: q.has('test'),
      stack: q.get('stack') ? +q.get('stack') || 1 : 0, trace: q.has('trace'), traceN: +q.get('tracen') || 3, jitTrace: +q.get('jittrace') || 0,
      lcTrace: q.has('lctrace'), vfsTrace: q.has('vfstrace'), asTrace: q.has('astrace'), verbose: q.has('verbose'), fontLog: q.has('fontlog'), glLog: q.has('gllog'),
      store: q.has('nostore') ? null : undefined,
      openURL: q.has('test') ? (() => {}) : undefined, allowScriptAccess: q.get('allowscriptaccess') || undefined, allowNetworking: q.get('allownetworking') || undefined, pageUrl: q.get('pageurl') || undefined,
      // test pages answer a SharedObject storage request at once: ?storage=allow, otherwise deny (no Settings panel)
      storageRequest: q.has('test') ? (r) => r.answer(q.get('storage') === 'allow') : undefined,
    });
    if (q.has('fit')) addEventListener('resize', () => player.resize());
    const resize = player.resize;
    player.resize = (w, h) => { if (w > 0 && h > 0) { sz[0] = w; sz[1] = h; } resize(); };   // tests: the element's new CSS size
  } catch (e) { player.error = e.message; log('error: ' + e.message + '\n' + (e.stack || '')); }
})();
