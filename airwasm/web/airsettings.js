// Flash Player's Settings panel and About box for the AIR-based player, drawn with the vendored 7.css like the context
// menu (web/ctxmenu.js). Settings are kept in localStorage per site (the page's origin), as Flash Player keeps them per
// domain:
//   Privacy        camera and microphone: ask / allow / deny (airhost.js answers AVCaptureDevice's authorization)
//   Local Storage  how much the site's movies may keep (SharedObjects and files, airhost.js o.store); what is kept now,
//                  and a button that deletes it
// window.FlashSettings = { open(player, tab), about(player), get(), limitBytes() }
(function () {
  const KEY = 'fwair.settings:' + location.origin;
  const LIMITS = [['None', 0], ['10 KB', 10 << 10], ['100 KB', 100 << 10], ['1 MB', 1 << 20], ['10 MB', 10 << 20], ['Unlimited', -1]];
  const DEF = { privacy: 'ask', limit: 2 };   // Flash Player's defaults: ask, 100 KB
  const ls = () => { try { return window.localStorage; } catch (e) { return null; } };
  function get() { try { return Object.assign({}, DEF, JSON.parse((ls() && ls().getItem(KEY)) || '{}')); } catch (e) { return Object.assign({}, DEF); } }
  function set(s) { try { ls().setItem(KEY, JSON.stringify(s)); } catch (e) { /* private browsing */ } }
  const limitBytes = () => LIMITS[get().limit][1];
  // what this site's movies keep: the fwair:<swf url>:<path> entries (airhost.js), counted as stored (base64 / 4 * 3)
  function used() {
    const s = ls(); let n = 0, files = 0; if (!s) return [0, 0];
    for (let i = 0; i < s.length; i++) { const k = s.key(i); if (k && k.startsWith('fwair:') && k.startsWith('fwair:' + location.origin)) { n += (s.getItem(k) || '').length * 3 / 4; files++; } }
    return [n, files];
  }
  function clear() { const s = ls(); if (!s) return; const ks = []; for (let i = 0; i < s.length; i++) { const k = s.key(i); if (k && k.startsWith('fwair:' + location.origin)) ks.push(k); } ks.forEach((k) => s.removeItem(k)); }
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

  function open(player, tab) {
    const s = get(), host = location.host || 'this computer';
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
    sel.addEventListener('change', () => { const c = get(); c.limit = +sel.value; set(c); });
    body.querySelector('#fs-p-' + s.privacy).checked = true;
    body.querySelectorAll('input[name=fs-p]').forEach((r) => r.addEventListener('change', () => { const c = get(); c.privacy = r.value; set(c); }));
    const showUsed = () => { const [n, f] = used(); body.querySelector('.fs-used').textContent = kb(n) + (f ? ` in ${f} file${f > 1 ? 's' : ''}` : ''); };
    showUsed();
    body.querySelector('.fs-del').addEventListener('click', () => { clear(); showUsed(); });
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
  window.FlashSettings = { open, about, close, get, set, limitBytes, used, clear };
})();
