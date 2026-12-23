// The page's cameras and microphones for the player (airwasm/plat/capture.c, objc/fw/Audio.m), through getUserMedia.
//
// Two questions stand between a movie and a device: Flash Player's own (o.privacy, o.ask: the Settings panel's privacy
// question, for the movie's site), and the browser's, asked once Flash Player's is answered with Allow. Until both are
// answered the Camera or Microphone is muted; then the movie gets its status event. The browser shows no names before
// that, and only one device of each kind.
// makeAIRCapture({ u8, log, privacy() -> 'allow' | 'deny' | 'ask', ask(answer), prompt, setting(name) })
// prompt(kind) false: the browser's question is not raised for that kind (the Settings panel: its camera tab waits for a
// click before it shows the picture, but the microphone tab would ask by being opened)
// -> { env, ready, ... }
(function (root) {
  const CAMERA = 1, MIC = 2, KINDS = { [CAMERA]: ['videoinput', 'camera', 'Camera', 'video'], [MIC]: ['audioinput', 'microphone', 'Microphone', 'audio'] };
  const WORKLET = `registerProcessor('flash-mic', class extends AudioWorkletProcessor {
    constructor() { super(); this.b = new Float32Array(1024); this.n = 0; }
    process(i) { const c = i[0]; if (c && c[0]) { const m = c[0].length; for (let k = 0; k < m; k++) { let v = 0; for (const a of c) v += a[k]; this.b[this.n++] = v / c.length;
      if (this.n === 1024) { this.port.postMessage(this.b); this.b = new Float32Array(1024); this.n = 0; } } } return true; } })`;
  function makeAIRCapture(o) {
    const md = typeof navigator !== 'undefined' && navigator.mediaDevices && navigator.mediaDevices.getUserMedia ? navigator.mediaDevices : null;
    const enc = new TextEncoder(), log = o.log || (() => {});
    const list = { [CAMERA]: [], [MIC]: [] }, perm = { [CAMERA]: 'prompt', [MIC]: 'prompt' }, told = { [CAMERA]: false, [MIC]: false };
    const cams = new Map(), mics = new Map(), held = { [CAMERA]: null, [MIC]: null };   // held: a track the browser's question gave, until it is used
    let micIds = 0, changed = 0, asked = 0, asking = false, refused = false, prompting = 0, closed = false;

    async function refresh() {
      let d = []; try { d = await md.enumerateDevices(); } catch (e) { log('[capture] ' + e.message); }
      for (const k of [CAMERA, MIC]) {
        // the ones already handed out keep their places; Chrome's "default" and "communications" microphones are aliases of others
        let now = d.filter((x) => x.kind === KINDS[k][0]); const real = now.filter((x) => !/^(default|communications)$/.test(x.deviceId)); if (real.length) now = real;
        const old = list[k];
        if (old.every((x) => !x.deviceId)) list[k] = now;                 // only placeholders so far
        else list[k] = old.map((x) => now.find((y) => y.deviceId === x.deviceId) || x).concat(now.filter((y) => !old.some((x) => x.deviceId === y.deviceId)));
      }
    }
    const watched = [], watch = async (k) => {   // the browser may already have an answer for this site
      try {
        const s = await navigator.permissions.query({ name: KINDS[k][1] }); if (closed) return; watched.push(s); if (perm[k] === 'prompt') perm[k] = s.state;
        s.onchange = () => { if (closed || prompting & k) return; const was = perm[k]; perm[k] = s.state; if (s.state === 'denied') release(k); if ((was === 'granted') !== (s.state === 'granted') && o.privacy() === 'allow') { changed |= k; sync(); } };
      } catch (e) { /* not known here (Firefox, Safari): asked when a movie wants the device */ }
    };
    const ready = md ? Promise.all([refresh(), watch(CAMERA), watch(MIC)]) : Promise.resolve();
    if (md && md.addEventListener) md.addEventListener('devicechange', refresh);

    // the browser's question, for one or both kinds at once
    async function prompt(kinds) {
      kinds &= ~prompting; for (const k of [CAMERA, MIC]) if (kinds & k && perm[k] !== 'prompt') { kinds &= ~k; changed |= k; }
      if (!kinds) { sync(); return; }
      prompting |= kinds;
      const want = {}; if (kinds & CAMERA) want.video = videoWish(); if (kinds & MIC) want.audio = audioWish();
      try {
        const st = await md.getUserMedia(want);
        for (const t of st.getTracks()) { const k = t.kind === 'video' ? CAMERA : MIC; perm[k] = 'granted'; if (closed || held[k]) t.stop(); else { held[k] = t; setTimeout(() => { if (held[k] === t) { held[k] = null; t.stop(); } }, 5000); } }
        await refresh();
      } catch (e) {
        log('[capture] ' + e.name + ': ' + e.message);
        if (kinds === (CAMERA | MIC) && !/^(NotAllowed|Security)Error$/.test(e.name)) { prompting &= ~kinds; await Promise.all([prompt(CAMERA), prompt(MIC)]); return; }   // one of them is missing or busy
        for (const k of [CAMERA, MIC]) if (kinds & k) { perm[k] = 'denied'; told[k] = true; }
      }
      prompting &= ~kinds; changed |= kinds; if (!closed) sync();
    }
    function question(kinds) {   // Flash Player's; one at a time, for all that was asked meanwhile
      asked |= kinds; if (asking) return; asking = true;
      setTimeout(() => {
        if (closed) return;
        const answer = (ok) => { if (!asking) return; asking = false; const k = asked; asked = 0; if (ok && o.privacy() !== 'deny') prompt(k); else { refused = true; changed |= CAMERA | MIC; } };   // not asked again unless the panel is used
        if (o.ask) o.ask(answer); else answer(false);
      }, 0);
    }
    function muted(kinds, ask) {
      if (!md) return 1;
      const p = o.privacy(); let m = 0;
      for (const k of [CAMERA, MIC]) {
        if (!(kinds & k) || (p === 'allow' && perm[k] === 'granted')) continue;
        m = 1; if (!ask || p === 'deny' || (p === 'ask' && refused)) continue;
        if (perm[k] === 'denied') { if (!told[k]) { told[k] = true; changed |= k; } }      // the browser has said no: nothing to ask
        else if (p === 'allow') { if (!(prompting & k) && !(o.prompt && !o.prompt(k))) prompt(k); } else question(k);
      }
      return m;
    }
    // the Settings panel's Allow or Deny
    const privacyChanged = () => { refused = false; changed |= CAMERA | MIC; if (o.privacy() === 'deny') { release(CAMERA); release(MIC); } else sync(); };

    const videoWish = () => { const c = [...cams.values()].pop(); return c ? camWish(c) : { width: { ideal: 640 }, height: { ideal: 480 } }; };
    const audioWish = () => { const m = [...mics.values()].pop(); return m ? micWish(m) : micWish({ index: 0, echo: 1 }); };
    const device = (k, i) => { const d = list[k][i]; return d && d.deviceId ? { deviceId: { ideal: d.deviceId } } : {}; };
    const camWish = (c) => Object.assign({ width: { ideal: c.w }, height: { ideal: c.h }, frameRate: { ideal: Math.max(1, c.fps) } }, device(CAMERA, c.index));
    const micWish = (m) => Object.assign({ echoCancellation: !!m.echo, noiseSuppression: !!m.echo, autoGainControl: false }, device(MIC, m.index));
    const sameDevice = (t, k, i) => { const d = list[k][i], s = t.getSettings ? t.getSettings() : {}; return !d || !d.deviceId || !s.deviceId || s.deviceId === d.deviceId || (!i && /^(default|communications)$/.test(s.deviceId)); };
    async function track(k, i, wish) {   // the held one when it is this device's, else a new one
      const t = held[k];
      if (t && t.readyState === 'live' && sameDevice(t, k, i)) { held[k] = null; if (t.applyConstraints) await t.applyConstraints(wish).catch(() => {}); return t; }
      const st = await md.getUserMedia({ [KINDS[k][3]]: wish }); return st.getTracks()[0];
    }
    // starts what the movie runs and may use
    function sync() {
      for (const c of cams.values()) if (!c.track && !c.starting && !muted(CAMERA, false)) startCam(c);
      for (const m of mics.values()) if (m.on && !m.track && !m.starting && !muted(MIC, false)) startMic(m);
    }
    function release(k) {
      if (held[k]) { held[k].stop(); held[k] = null; }
      if (k === CAMERA) for (const c of cams.values()) stopCam(c); else for (const m of mics.values()) stopMic(m);
    }

    // ---- camera: the stream plays in a <video>; a picture is drawn from it when the player pulls one
    async function startCam(c) {
      c.starting = true;
      try {
        const t = await track(CAMERA, c.index, camWish(c)); if (cams.get(c.index) !== c || closed) { keep(CAMERA, t); return; }
        c.track = t; const v = c.video = document.createElement('video'); v.muted = true; v.playsInline = true; v.srcObject = new MediaStream([t]);
        const tick = () => { if (c.video !== v) return; c.fresh = true; v.requestVideoFrameCallback(tick); };
        if (v.requestVideoFrameCallback) v.requestVideoFrameCallback(tick);
        await v.play();
      } catch (e) { log('[capture] camera: ' + e.name + ': ' + e.message); if (/^(NotAllowed|Security)Error$/.test(e.name)) { perm[CAMERA] = 'denied'; changed |= CAMERA; } }
      finally { c.starting = false; }
    }
    // a movie that changes the size stops and starts the camera: the track waits a moment for that
    function keep(k, t) { if (held[k] || closed) { t.stop(); return; } held[k] = t; setTimeout(() => { if (held[k] === t) { held[k] = null; t.stop(); } }, 1000); }
    function stopCam(c, again) { const t = c.track; c.track = null; if (c.video) { c.video.srcObject = null; c.video = null; } c.fresh = false; if (t) { if (again) keep(CAMERA, t); else t.stop(); } }

    // ---- microphone: an AudioContext at the player's rate resamples; the samples wait in a ring of two seconds
    async function startMic(m) {
      m.starting = true;
      try {
        const t = await track(MIC, m.index, micWish(m)); if (!mics.has(m.id) || !m.on || closed) { keep(MIC, t); return; }
        m.track = t; const st = new MediaStream([t]); let ac = null, src;
        try { ac = new AudioContext({ sampleRate: m.rate }); src = ac.createMediaStreamSource(st); } catch (e) { if (ac) ac.close(); ac = new AudioContext(); src = ac.createMediaStreamSource(st); }   // Firefox joins only equal rates
        m.ac = ac; m.src = src; m.step = ac.sampleRate / m.rate; m.pos = 0; m.prev = 0;
        const quiet = ac.createGain(); quiet.gain.value = 0; quiet.connect(ac.destination);
        let node = null;
        if (ac.audioWorklet) try {
          const u = URL.createObjectURL(new Blob([WORKLET], { type: 'text/javascript' })); try { await ac.audioWorklet.addModule(u); } finally { URL.revokeObjectURL(u); }
          node = new AudioWorkletNode(ac, 'flash-mic'); node.port.onmessage = (e) => take(m, e.data);
        } catch (e) { node = null; }                                  // the page's CSP has no blob: scripts
        if (m.ac !== ac) return;
        if (!node) { node = ac.createScriptProcessor(1024, 1, 1); node.onaudioprocess = (e) => take(m, e.inputBuffer.getChannelData(0)); }
        m.node = node; src.connect(node); node.connect(quiet);
        if (ac.state === 'suspended') ac.resume().catch(() => {});
      } catch (e) { log('[capture] microphone: ' + e.name + ': ' + e.message); if (/^(NotAllowed|Security)Error$/.test(e.name)) { perm[MIC] = 'denied'; changed |= MIC; } }
      finally { m.starting = false; }
    }
    function put(m, v) { m.ring[m.w % m.ring.length] = v; m.w++; if (m.w - m.r > m.ring.length) m.r = m.w - m.ring.length; }
    function take(m, a) {
      if (!m.on) return;
      if (m.step === 1) { for (let i = 0; i < a.length; i++) put(m, a[i]); return; }
      for (; m.pos < a.length; m.pos += m.step) { const i = Math.floor(m.pos), f = m.pos - i, x = i ? a[i - 1] : m.prev; put(m, x + (a[i] - x) * f); }
      m.pos -= a.length; m.prev = a[a.length - 1];
    }
    function stopMic(m, again) {
      const t = m.track, ac = m.ac; m.track = m.ac = null; if (m.node) { m.node.disconnect(); m.node.onaudioprocess = null; if (m.node.port) m.node.port.onmessage = null; m.node = null; } if (m.src) { m.src.disconnect(); m.src = null; }
      if (ac) ac.close().catch(() => {}); if (t) { if (again) keep(MIC, t); else t.stop(); }
    }

    const name = (k, i) => { const d = list[k][i]; return d && d.label ? d.label : KINDS[k][2] + (i ? ' ' + (i + 1) : ''); };
    const text = (s, p, cap) => { let b = enc.encode(s); if (b.length >= cap) { let n = cap - 1; while ((b[n] & 0xc0) === 0x80) n--; b = b.subarray(0, n); } const m = o.u8(); m.set(b, p); m[p + b.length] = 0; };
    const env = {
      host_cap_count: (k) => list[k].length,
      host_cap_name: (k, i, p, cap) => { text(name(k, i), p, cap); return 1; },
      host_cap_default: (k, p, cap) => { const s = o.setting && o.setting('default' + KINDS[k][2]); if (!s) return 0; text(String(s), p, cap); return 1; },
      host_av_muted: (k, ask) => muted(k, !!ask),
      host_av_changed: () => { const c = changed; changed = 0; return c; },
      host_cam_start: (i, w, h, fps) => { const c = { index: i, w, h, fps, track: null, video: null, fresh: false, t: -1 }; cams.set(i, c); if (!muted(CAMERA, true)) startCam(c); },
      host_cam_stop: (i) => { const c = cams.get(i); if (c) { cams.delete(i); stopCam(c, true); } },
      host_cam_fresh: (i) => { const c = cams.get(i), v = c && c.video; return v && v.readyState >= 2 && (v.requestVideoFrameCallback ? c.fresh : v.currentTime !== c.t) ? 1 : 0; },
      host_cam_pull: (i, p, w, h) => {   // scaled to cover w x h, the rest cut off on both sides
        const c = cams.get(i), v = c && c.video; if (!v || !v.videoWidth) return 0;
        c.fresh = false; c.t = v.currentTime;
        if (!c.cv) c.cv = document.createElement('canvas'); if (c.cv.width !== w || c.cv.height !== h) { c.cv.width = w; c.cv.height = h; c.g = null; }
        const g = c.g || (c.g = c.cv.getContext('2d', { willReadFrequently: true, alpha: false })), s = Math.max(w / v.videoWidth, h / v.videoHeight), W = v.videoWidth * s, H = v.videoHeight * s;
        g.setTransform(1, 0, 0, -1, 0, h); g.drawImage(v, (w - W) / 2, (h - H) / 2, W, H);
        o.u8().set(g.getImageData(0, 0, w, h).data, p); return 1;
      },
      host_mic_open: (i, rate, ch, echo) => { const id = ++micIds; mics.set(id, { id, index: Math.max(0, i), rate, ch, echo: echo || (o.setting && o.setting('echosuppression')) ? 1 : 0, on: false, ring: new Float32Array(Math.ceil(rate * 2)), w: 0, r: 0, track: null }); return id; },
      host_mic_run: (id, on) => { const m = mics.get(id); if (!m) return; m.on = !!on; if (!on) stopMic(m, true); else if (!muted(MIC, true)) startMic(m); },
      host_mic_avail: (id) => { const m = mics.get(id); return m ? m.w - m.r : 0; },
      host_mic_read: (id, p, frames, bits) => {
        const m = mics.get(id), n = m.ring.length, out = bits === 16 ? new Int16Array(o.u8().buffer, p, frames * m.ch) : new Int8Array(o.u8().buffer, p, frames * m.ch), top = bits === 16 ? 32767 : 127;
        for (let i = 0, k = 0; i < frames; i++) { const v = Math.max(-1, Math.min(1, m.ring[m.r++ % n])) * top; for (let c = 0; c < m.ch; c++) out[k++] = Math.round(v); }
      },
      host_mic_close: (id) => { const m = mics.get(id); if (m) { mics.delete(id); stopMic(m, true); } },
    };
    const close = () => { closed = true; for (const s of watched) s.onchange = null; release(CAMERA); release(MIC); cams.clear(); mics.clear(); if (md && md.removeEventListener) md.removeEventListener('devicechange', refresh); };
    return { env, ready, privacyChanged, close, micName: () => (list[MIC].length ? name(MIC, 0) : ''), get active() { return { cameras: [...cams.values()].filter((c) => c.track).length, microphones: [...mics.values()].filter((m) => m.track).length }; } };
  }
  const api = { makeAIRCapture };
  if (typeof module !== 'undefined') module.exports = api; else Object.assign(root, api);
})(typeof globalThis !== 'undefined' ? globalThis : this);
