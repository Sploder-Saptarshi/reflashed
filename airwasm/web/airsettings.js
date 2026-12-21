// Flash Player's Settings panel and About box for the AIR-based player, drawn with the vendored 7.css like the context
// menu (web/ctxmenu.js). Settings are kept in localStorage per site (the page's origin), as Flash Player keeps them per
// domain:
//   Privacy        camera and microphone: ask / allow / deny (airhost.js answers AVCaptureDevice's authorization)
//   Local Storage  how much the site's movies may keep (SharedObjects and files, airhost.js o.store); what is kept now,
//                  and a button that deletes it
// The Local Storage limit is kept per site, the host of the movie's URL (Flash Player's domain), 100 KB unless the user
// chose otherwise; a flush() that needs more asks the user (requestStorage: the settings movie's storage request).
// window.FlashSettings = { open(player, tab), about(player), get(), limitBytes(url), requestStorage(player, req) }
(function () {
  const KEY = 'fwair.settings:' + location.origin;
  const LIMITS = [['None', 0], ['10 KB', 10 << 10], ['100 KB', 100 << 10], ['1 MB', 1 << 20], ['10 MB', 10 << 20], ['Unlimited', -1]];
  const DEF = { privacy: 'ask', limit: 2 };   // Flash Player's defaults: ask, 100 KB
  const ls = () => { try { return window.localStorage; } catch (e) { return null; } };
  function get() { try { return Object.assign({}, DEF, JSON.parse((ls() && ls().getItem(KEY)) || '{}')); } catch (e) { return Object.assign({}, DEF); } }
  function set(s) { try { ls().setItem(KEY, JSON.stringify(s)); } catch (e) { /* private browsing */ } }
  const hostOf = (u) => { try { return new URL(u, location.href).hostname || 'localhost'; } catch (e) { return location.hostname || 'localhost'; } };
  const limitIndex = (host) => { const l = get().limits || {}; return l[host] !== undefined ? l[host] : DEF.limit; };
  const setLimit = (host, i) => { const c = get(); c.limits = Object.assign({}, c.limits, { [host]: i }); set(c); };
  const limitBytes = (url) => LIMITS[limitIndex(hostOf(url || location.href))][1];
  // what a site's SharedObjects take: airhost.js keeps them as "fwair:so:/Documents/#SharedObjects/<random>/<site>/..."
  // (base64, counted as stored: / 4 * 3); Flash Player names a site's folder after its host (#localhost for localhost)
  const isSite = (k, host) => k.startsWith('fwair:so:') && (k.includes('/' + host + '/') || k.includes('/#' + host + '/'));
  function used(host) {
    const s = ls(); let n = 0, files = 0; if (!s) return [0, 0];
    for (let i = 0; i < s.length; i++) { const k = s.key(i); if (k && isSite(k, host) && k.endsWith('.sol')) { n += (s.getItem(k) || '').length * 3 / 4; files++; } }
    return [n, files];
  }
  function clear(host) { const s = ls(); if (!s) return; const ks = []; for (let i = 0; i < s.length; i++) { const k = s.key(i); if (k && isSite(k, host)) ks.push(k); } ks.forEach((k) => s.removeItem(k)); }
  const kb = (n) => n < 1024 ? n.toFixed(0) + ' bytes' : (n / 1024).toFixed(n < 10240 ? 1 : 0) + ' KB';

  let open_ = null;
  function close() { if (open_) { open_.remove(); open_ = null; } }
  // centred on the player, as Flash Player draws its panel over the movie (the page's centre when there is none)
  function dialog(title, body, width, player) {
    close();
    const w = document.createElement('div'); w.className = 'win7'; w.id = 'flash-settings';
    w.style.cssText = 'position:fixed;inset:0;z-index:2147483646;background:rgba(0,0,0,.15);color:#000';
    w.innerHTML = `<div class="window active" style="width:${width || 340}px"><div class="title-bar"><div class="title-bar-text"></div>` +
      `<div class="title-bar-controls"><button aria-label="Close" class="is-close"></button></div></div><div class="window-body has-space"></div></div>`;
    const win = w.firstChild; win.style.position = 'absolute';
    w.querySelector('.title-bar-text').textContent = title;
    w.querySelector('.window-body').appendChild(body);
    w.querySelector('.is-close').addEventListener('click', close);
    w.addEventListener('pointerdown', (e) => { if (e.target === w) close(); });
    w.addEventListener('keydown', (e) => { if (e.key === 'Escape') close(); });
    w.addEventListener('contextmenu', (e) => e.preventDefault());
    document.body.appendChild(w); open_ = w;
    const r = player && player.canvas ? player.canvas.getBoundingClientRect() : { left: 0, top: 0, width: innerWidth, height: innerHeight };
    const b = win.getBoundingClientRect();
    win.style.left = Math.max(0, Math.min(innerWidth - b.width, r.left + (r.width - b.width) / 2)) + 'px';
    win.style.top = Math.max(0, Math.min(innerHeight - b.height, r.top + (r.height - b.height) / 2)) + 'px';
    return w;
  }
  const el = (h) => { const d = document.createElement('div'); d.innerHTML = h; return d; };

  // Flash Player's own Settings panel: the settings movie built into Flash Player 35 (tools/air/fp35settings.py ->
  // assets/settings.swf, Adobe's data, built per workspace) played by a second AIR player on a 215 x 138 canvas centred
  // over the movie, as SettingsManager::ShowSettings shows it (a modal layer: the movie gets no input meanwhile).
  // The movie keeps its choices in its own SharedObjects and answers through AlertResponse (fp35settings.py's
  // wrapper reports it as a flashwasm-settings.invalid URL): 'klimit' (local storage limit), 'ok' (Close).
  const KLIM = [0, 10, 100, 1000, 10000, -1];   // LIMITS in KB, as the movie's klimit
  const swfCache = new Map();
  const settingsSwf = (url) => { if (!swfCache.has(url)) swfCache.set(url, fetch(url).then((r) => (r.ok ? r.arrayBuffer() : null)).catch(() => null)); return swfCache.get(url); };
  let swfPlayer = null, pending = null;   // pending: a storage request's answer(ok), until the user answers
  function closeSwf() { if (swfPlayer) { try { swfPlayer.stop(); } catch (e) { /* stopped */ } swfPlayer = null; } if (pending) { const a = pending; pending = null; a(false); } }
  // req (requestStorage): the movie's site asks for room; the settings movie's storage request (inputState.Mode 1)
  async function openSwf(player, req) {
    const so = player && player.startOpts; if (!so || !window.AIRPlayer) return false;
    const url = new URL('settings.swf', so.assets || location.href).href, bytes = await settingsSwf(url); if (!bytes) return false;
    close();
    const cv = player.canvas, box = cv.parentNode, r = cv.getBoundingClientRect(), W = 215, H = 138;
    // SettingsManager::CanDisplay: the panel only opens when the player's area holds it whole (a request is refused)
    if (r.width < W || r.height < H) { if (req) req.answer(false); return 'small'; }
    const w = document.createElement('div'); w.id = 'flash-settings';
    if (getComputedStyle(box).position === 'static') box.style.position = 'relative';
    w.style.cssText = `position:absolute;left:${cv.offsetLeft}px;top:${cv.offsetTop}px;width:${r.width}px;height:${r.height}px;z-index:2147483646;` +
      'overflow:hidden;background:rgba(0,0,0,.5);line-height:0';
    const c = document.createElement('canvas'); c.tabIndex = 0; c.style.cssText = 'position:absolute;outline:none';
    // centred in the player's area at 1:1 whatever the movie's scale mode (SettingsManager::DoLayout); follows its size
    const place = () => { const b = cv.getBoundingClientRect();
      Object.assign(w.style, { left: cv.offsetLeft + 'px', top: cv.offsetTop + 'px', width: b.width + 'px', height: b.height + 'px' });
      c.style.left = Math.floor((b.width - W) / 2) + 'px'; c.style.top = Math.floor((b.height - H) / 2) + 'px'; };
    place(); const ro = window.ResizeObserver ? new ResizeObserver(place) : null; if (ro) ro.observe(cv);
    w.appendChild(c); w.addEventListener('contextmenu', (e) => e.preventDefault());
    // the movie behind is dimmed and gets no input until the panel closes: clicks and keys stay with the panel
    for (const t of ['pointerdown', 'pointerup', 'pointermove', 'mousedown', 'mouseup', 'mousemove', 'click', 'dblclick', 'wheel', 'touchstart', 'touchend'])
      w.addEventListener(t, (e) => { e.stopPropagation(); if (e.target === w && (t === 'pointerdown' || t === 'mousedown')) { e.preventDefault(); c.focus(); } }, { passive: false });
    for (const t of ['keydown', 'keyup', 'keypress']) w.addEventListener(t, (e) => e.stopPropagation());
    box.appendChild(w); open_ = w; w.remove = ((rm) => () => { if (ro) ro.disconnect(); closeSwf(); rm.call(w); try { cv.focus(); } catch (e) { /* gone */ } })(w.remove);
    const swfUrl = so.swfUrl || location.href, host = hostOf(swfUrl), [n] = used(host);
    const kneed = req ? Math.ceil(req.need / 1024) : 0;
    const fv = new URLSearchParams({ is_Mode: req ? '1' : '0', is_domain: host, is_url: swfUrl,
      is_kcurrent: String(req ? kneed : Math.ceil(n / 1024)), is_klimit: String(KLIM[limitIndex(host)]) }).toString();
    if (req) pending = req.answer;
    const respond = (u) => {
      const m = /^http:\/\/flashwasm-settings\.invalid\/([^?]*)\??(.*)$/.exec(u); if (!m) return;
      const q = new URLSearchParams(m[2]), what = decodeURIComponent(m[1]);
      // the storage request: Allow calls pop_changeKlimit(-2) ("what was asked for"), Deny leaves klimit; both answer 'ok'
      if (what === 'ok' && req && pending) {
        const ok = q.get('klimit') === '-2', a = pending; pending = null;
        if (ok) setLimit(host, LIMITS.findIndex(([, b]) => b < 0 || b >= req.need));
        a(ok); close(); return;
      }
      if (what === 'ok') { close(); return; }
      if (what === 'klimit' && q.get('klimit') !== '') { const k = Number(q.get('klimit')); let i = KLIM.indexOf(k);
        if (i < 0) i = k < 0 ? KLIM.length - 1 : KLIM.findIndex((x) => x >= k); if (i < 0) i = KLIM.length - 1; setLimit(host, i); }
    };
    try {
      swfPlayer = await window.AIRPlayer.start(c, Object.assign({}, so, { player: null, swf: new Uint8Array(bytes), swfUrl: url, appSandbox: true, name: 'settings.swf', store: req ? null : so.store,   // a request starts from no remembered answer
        size: () => [W, H], flashVars: fv, eiTarget: {}, objectId: '', keys: c, menu: false, openURL: respond, log: () => {}, storeLimit: () => -1, onError: () => close() }));
      if (open_ !== w) closeSwf(); else c.focus();
    } catch (e) { close(); return false; }
    return true;
  }

  async function open(player, tab) {
    if (await openSwf(player)) return;   // true, or 'small': the player's area is smaller than the panel, nothing opens
    openHtml(player, tab);
  }
  // a movie's flush() needs more room than its site may keep: Flash Player's storage request, answered once
  async function requestStorage(player, req) {
    if (pending) { req.answer(false); return; }
    if (await openSwf(player, req)) return;   // 'small': refused, as Flash Player can't show the request
    const host = hostOf((player && player.startOpts && player.startOpts.swfUrl) || location.href);
    const body = el(`<p><b class="fs-host"></b> is requesting permission to store information on your computer.</p>
<p>Requested: up to <span class="fs-need"></span><br>Currently used: <span class="fs-used"></span></p>
<section style="display:flex;justify-content:flex-end;gap:6px;margin-top:10px"><button type="button" class="fs-allow">Allow</button><button type="button" class="fs-deny">Deny</button></section>`);
    body.querySelector('.fs-host').textContent = host;
    const lvl = LIMITS.findIndex(([, b]) => b < 0 || b >= req.need);
    body.querySelector('.fs-need').textContent = LIMITS[lvl][0]; body.querySelector('.fs-used').textContent = kb(req.used);
    pending = req.answer;
    const answer = (ok) => { if (ok) setLimit(host, lvl); const a = pending; pending = null; close(); if (a) a(ok); };
    body.querySelector('.fs-allow').addEventListener('click', () => answer(true));
    body.querySelector('.fs-deny').addEventListener('click', () => answer(false));
    const w = dialog('Adobe Flash Player Settings', body, 340, player);
    w.remove = ((rm) => () => { rm.call(w); if (pending) { const a = pending; pending = null; a(false); } })(w.remove);
  }
  function openHtml(player, tab) {
    const host = hostOf((player && player.startOpts && player.startOpts.swfUrl) || location.href), s = Object.assign(get(), { limit: limitIndex(host) });
    const body = el(`<menu role="tablist" aria-label="Flash Player Settings"><button role="tab" aria-controls="fs-privacy">Privacy</button><button role="tab" aria-controls="fs-storage">Local Storage</button></menu>
<article role="tabpanel" id="fs-privacy"><p>Allow <b class="fs-host"></b> to use your camera and microphone?</p>
<div class="group"><div><input type="radio" id="fs-p-ask" name="fs-p" value="ask"><label for="fs-p-ask">Ask me when a movie wants them</label></div>
<div><input type="radio" id="fs-p-allow" name="fs-p" value="allow"><label for="fs-p-allow">Allow</label></div>
<div><input type="radio" id="fs-p-deny" name="fs-p" value="deny"><label for="fs-p-deny">Deny</label></div></div></article>
<article role="tabpanel" id="fs-storage" hidden><p>Local storage for <b class="fs-host"></b></p>
<p>Currently used: <span class="fs-used"></span></p>
<div class="field-row"><label for="fs-limit">Limit:</label><select id="fs-limit"></select></div>
<p><button type="button" class="fs-del">Delete stored data</button></p></article>
<section style="display:flex;justify-content:flex-end;margin-top:10px"><button type="button" class="fs-ok">Close</button></section>`);
    body.querySelectorAll('.fs-host').forEach((b) => { b.textContent = host; });
    const sel = body.querySelector('#fs-limit');
    LIMITS.forEach(([t], i) => { const o = document.createElement('option'); o.value = i; o.textContent = t; if (i === s.limit) o.selected = true; sel.appendChild(o); });
    sel.addEventListener('change', () => setLimit(host, +sel.value));
    body.querySelector('#fs-p-' + s.privacy).checked = true;
    body.querySelectorAll('input[name=fs-p]').forEach((r) => r.addEventListener('change', () => { const c = get(); c.privacy = r.value; set(c); }));
    const showUsed = () => { const [n, f] = used(host); body.querySelector('.fs-used').textContent = kb(n) + (f ? ` in ${f} file${f > 1 ? 's' : ''}` : ''); };
    showUsed();
    body.querySelector('.fs-del').addEventListener('click', () => { clear(host); showUsed(); });
    body.querySelector('.fs-ok').addEventListener('click', close);
    const tabs = [...body.querySelectorAll('[role=tab]')];
    const pick = (t) => { for (const b of tabs) { const on = b === t; b.setAttribute('aria-selected', on); body.querySelector('#' + b.getAttribute('aria-controls')).hidden = !on; } };
    tabs.forEach((b) => b.addEventListener('click', () => pick(b)));
    pick(tabs[tab === 'storage' ? 1 : 0]);
    dialog('Adobe Flash Player Settings', body, 340, player);
  }
  function about(player) {
    const js = player && player.host && player.host.jitStats, jit = js && js.n ? `on, ${js.n} methods compiled` : 'off';
    const body = el(`<p><b>Flash WASM</b> (AIR engine)</p>
<p>Adobe AIR 32 runtime from its iOS bitcode, with Flash Player 35's ActionScript 1 and 2 engine, compiled to WebAssembly.</p>
<p>ActionScript 3 JIT: <span class="fs-jit"></span></p>
<p style="font-size:8pt;color:#555">Fonts: Liberation 2.1.5 (SIL Open Font License 1.1). Menus: 7.css (MIT).</p>
<section style="display:flex;justify-content:flex-end"><button type="button" class="fs-ok">OK</button></section>`);
    body.querySelector('.fs-jit').textContent = jit;
    body.querySelector('.fs-ok').addEventListener('click', close);
    dialog('About Flash WASM', body, 360, player);
  }
  window.FlashSettings = { open, openHtml, about, close, get, set, limitBytes, used, clear, requestStorage };
})();
