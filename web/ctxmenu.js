// Windows 7 style context menu and the layer our windows are in, built from the vendored, unmodified 7.css (web/vendor/7css/7.scoped.css, MIT).
// Markup follows the 7.css docs: <div class="win7"><ul role="menu" class="can-hover"><li role="menuitem" tabindex="0"><button>..</button></li> ... class "has-divider" on <li> = separator.
// items: [{ id, label, enabled:false, checked:true (a tick; with check or group), divider:true (separator after), children:[...] }, { line:true } (a separator by itself)]
(function () {
  let host = null, closer = null;
  // The page's styles stay out of the menu and the windows (airsettings.js), whatever they say: each is in a shadow tree of its own, with its style
  // sheets, and in the browser's top layer (popover) where there is one, so that nothing around it clips, moves, fades or covers it either.
  // Only these are in there: the movie's element, its scripting methods and ExternalInterface do not go through them. The sheets are 7.css and
  // ctxmenu.css, from next to this script; the extension gives their text (tools/make_extension.sh, winstyle.js), as a page may forbid fetching.
  const HOST = ':host{all:initial!important;direction:ltr!important;unicode-bidi:isolate!important;display:contents!important}:host::before,:host::after{display:none!important;content:none!important}' +
    ':host(:popover-open){display:block!important;position:fixed!important;left:0!important;top:0!important;width:0!important;height:0!important;overflow:visible!important}';
  let sheet = null, css = HOST; const styles = []; try { sheet = new CSSStyleSheet(); } catch (e) { /* Firefox 100: a <style> in each layer */ }
  const rules = (t) => { css = t; if (sheet) sheet.replaceSync(t); else for (const s of styles) s.textContent = t; }, given = window.ReflashedWindowCSS, src = document.currentScript && document.currentScript.src; delete window.ReflashedWindowCSS; rules(HOST);
  const text = async (f) => { const r = await fetch(new URL(f, src || document.baseURI)); if (!r.ok) throw new Error(f + ': ' + r.status); return r.text(); };
  const ready = given ? Promise.resolve(rules(HOST + given)) : Promise.all([text('vendor/7css/7.scoped.css'), text('ctxmenu.css')]).then((c) => { rules(HOST + c.join('\n')); }).catch((e) => console.warn('[Reflashed] ' + e.message));
  // a page may forbid data: pictures too (the ticks, the X, a list's arrow): the class "drawn" has them drawn (ctxmenu.css)
  let pictures = null; const picture = () => pictures || (pictures = new Promise((ok) => { const i = new Image(); i.onload = () => ok(true); i.onerror = () => ok(false); i.src = 'data:image/gif;base64,R0lGODlhAQABAAAAACwAAAAAAQABAAA='; }));
  // el in a new layer over the page (or in the element parent: no top layer). Its host has el's id and "-host"; remove() takes both away
  function layer(el, parent) {
    const h = document.createElement('reflashed-window'), root = h.attachShadow({ mode: 'open' }); h.id = el.id + '-host'; if (sheet) root.adoptedStyleSheets = [sheet]; else { const s = document.createElement('style'); s.textContent = css; styles.push(s); root.append(s); } root.append(el); picture().then((is) => { if (!is) el.classList.add('drawn'); });
    (parent || document.documentElement).append(h); if (!parent && h.showPopover) try { h.popover = 'manual'; h.showPopover(); } catch (e) { h.removeAttribute('popover'); }
    el.remove = () => { h.remove(); const i = styles.indexOf(root.firstChild); if (i >= 0) styles.splice(i, 1); }; return root;
  }
  // Browser zoom counter-scale: a native menu keeps its physical size at any page zoom. Page zoom changes devicePixelRatio exactly like a HiDPI screen does, so dpr alone cannot tell them apart. Two detectors, first match wins:
  //  1. Chromium family: outerWidth is in unzoomed window px and innerWidth in CSS px, so outerWidth / innerWidth = page zoom. Trusted only when the ratio is a browser zoom preset (+-3%) AND dpr / zoom is a plausible OS scale
  //     (1, 1.25, 1.5 ... 5): docked devtools, side panels, popups give off-preset or implausible values and are ignored. Works when the page is loaded already zoomed.
  //  2. Otherwise / when 1 reports no zoom (Firefox: outerWidth/screen.width are zoomed too, so the ratio is always ~1): zoom = dpr / the dpr seen when this script loaded (FlashContextMenu.baseDpr), i.e. zoom changes made while the page is open. A page loaded at 200% is taken as 100%;
  //     moving the window to a screen with another scale looks like a zoom change (menu stays the same device size).
  // Overrides: FlashContextMenu.zoom (number or function), URL ?menuzoom=N (N=1 turns it off). Not handled: CSS `zoom` on html/body, pinch zoom (visualViewport.scale), zoom of a parent frame.
  const ZOOMS = [0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5], OS = [1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 3, 3.5, 4, 5], near = (v, list, tol) => { let best = null, bd = 1e9; for (const z of list) { const d = Math.abs(v / z - 1); if (d < bd) { bd = d; best = z; } } return bd <= tol ? best : null; };
  const base0 = window.devicePixelRatio || 1;
  function zoomFactor() {
    const cm = window.FlashContextMenu, o = cm && cm.zoom; if (typeof o === 'function') return o() || 1; if (typeof o === 'number' && o > 0) return o;
    const q = /[?&]menuzoom=([\d.]+)/.exec(location.search); if (q && +q[1] > 0) return +q[1];
    const dpr = window.devicePixelRatio || 1;
    if (window.outerWidth && window.innerWidth) { const z = near(window.outerWidth / window.innerWidth, ZOOMS, 0.03); if (z && z !== 1 && near(dpr / z, OS, 0.03)) return z; }   // ratio 1 = no zoom, or a browser (Firefox) whose outerWidth is zoomed too: fall through to the baseline
    const z = dpr / ((cm && cm.baseDpr) || base0); return Math.abs(z - 1) < 0.03 ? 1 : z; }
  function close() { if (host) { host.remove(); host = null; } if (closer) { closer(); closer = null; } }
  function build(items, pick, top) {
    const ul = document.createElement('ul'); ul.setAttribute('role', 'menu'); if (top) ul.className = 'can-hover';
    for (const it of items) {
      const li = document.createElement('li'); if (it.line) { li.setAttribute('role', 'separator'); ul.appendChild(li); continue; } li.setAttribute('role', 'menuitem'); li.tabIndex = 0; if (it.enabled === false) li.setAttribute('aria-disabled', 'true'); const pk = it.enabled === false ? () => {} : pick; if (it.divider) li.classList.add('has-divider');
      if (it.children) { li.setAttribute('aria-haspopup', 'true'); li.append(it.label); li.appendChild(build(it.children, pick, false)); }
      else if (it.group || it.check) { const id = 'w7m' + Math.random().toString(36).slice(2), i = document.createElement('input'), l = document.createElement('label'); i.type = 'checkbox'; i.id = id; i.checked = !!it.checked; l.htmlFor = id; l.textContent = it.label; li.append(i, l); li.addEventListener('click', (e) => { e.preventDefault(); pk(it, li); }); }
      else { const b = document.createElement('button'); b.type = 'button'; b.textContent = it.label; li.appendChild(b); li.addEventListener('click', () => pk(it, li)); }
      li.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); if (!it.children) pk(it, li); } });
      ul.appendChild(li);
    }
    return ul;
  }
  // the chosen item stays for a moment and fades away after the menu has gone, as on Windows
  function fade(li, w) {
    const r = li.getBoundingClientRect(), g = w.cloneNode(false), ul = document.createElement('ul'), z = r.width / li.offsetWidth || 1, c = li.cloneNode(true);
    g.className = 'win7 picked'; g.id = 'flash-ctxmenu-picked'; g.dataset.zoom = w.dataset.zoom; ul.setAttribute('role', 'menu'); c.classList.remove('has-divider'); ul.style.width = li.offsetWidth + 'px'; ul.appendChild(c); g.appendChild(ul);
    g.style.left = r.left + 'px'; g.style.top = r.top + 'px'; g.style.transformOrigin = '0 0'; g.style.transform = z !== 1 ? 'scale(' + z + ')' : ''; layer(g); setTimeout(() => g.remove(), 260);
  }
  // show(x, y, items) -> Promise<item|null>; closes on outside click, Esc, blur, resize
  function show(x, y, items) {
    close();
    return new Promise((res) => {
      const w = document.createElement('div'); w.className = 'win7'; w.id = 'flash-ctxmenu'; w.style.cssText = 'position:fixed;z-index:2147483647;left:0;top:0;visibility:hidden';
      let done = false; const fin = (v) => { if (done) return; done = true; close(); res(v); };
      const z = zoomFactor(); if (z !== 1) { w.style.transformOrigin = '0 0'; w.style.transform = 'scale(' + (1 / z) + ')'; } w.dataset.zoom = z;   // counter-scale: same physical size at any browser zoom
      w.appendChild(build(items, (it, li) => { fade(li, w); fin(it); }, true)); layer(w); host = w;
      const r = w.getBoundingClientRect(); w.style.left = Math.max(0, Math.min(x, innerWidth - r.width - 2)) + 'px'; w.style.top = Math.max(0, Math.min(y, innerHeight - r.height - 2)) + 'px'; w.style.visibility = '';
      const out = (e) => { if (!e.composedPath().includes(w)) { fin(null); } }, key = (e) => { if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); fin(null); } };
      const ev = [['pointerdown', out, true], ['contextmenu', (e) => { if (!e.composedPath().includes(w)) fin(null); else e.preventDefault(); }, true], ['keydown', key, true], ['blur', () => fin(null), false], ['resize', () => fin(null), false], ['wheel', () => fin(null), { passive: true }]];
      setTimeout(() => { if (done) return; for (const [n, f, o] of ev) window.addEventListener(n, f, o); }, 0);
      closer = () => { for (const [n, f, o] of ev) window.removeEventListener(n, f, o); }; w.addEventListener('contextmenu', (e) => e.preventDefault());
    });
  }
  // Default host menu shared by the JSPI host (web/pp.js) and the threads page (web/pp_t_host.js). st = { quality, flashMenu, onMenu } is the per-player state, canvas.dataset.menu records the pick (tests).
  async function showDefault(st, x, y, canvas) {
    const q = st.quality || 'high';
    const items = [{ id: 'q', label: 'Quality', children: ['low', 'medium', 'high'].map((k) => ({ id: 'q:' + k, group: 'q', checked: q === k, label: k[0].toUpperCase() + k.slice(1) })) },
      { id: 'settings', label: 'Settings...', divider: true }, { id: 'about', label: 'About Reflashed...' }];
    if (st.flashMenu) items.splice(0, items.length, ...st.flashMenu);
    const it = await show(x, y, items); if (canvas && canvas.dataset) canvas.dataset.menu = it ? it.id : 'cancel';
    if (!it) return; if (/^q:/.test(it.id)) st.quality = it.id.slice(2);
    if (it.id === 'about') alert('Reflashed: Flash content on WebAssembly.');
    if (st.onMenu) st.onMenu(it);
  }
  // Flash's own menu (PPB_Flash_Menu tree {type:0 normal,1 checkbox,2 separator,3 submenu; id, name, enabled, checked, sub}) -> items for show(); separator = divider on the previous item; checkbox state = 7.css radio-style check
  function flashItems(tree) {
    const out = []; let n = 0;
    for (const m of tree) { if (m.type === 2) { if (out.length) out[out.length - 1].divider = true; continue; }
      const it = { id: m.id, label: m.name.replace(/&&/g, '\u0001').replace(/&/g, '').replace(/\u0001/g, '&'), enabled: !!m.enabled };
      if (m.type === 3) it.children = flashItems(m.sub || []); else if (m.type === 1 || m.checked) { it.check = true; it.checked = !!m.checked; }
      out.push(it); }
    return out; }
  async function showFlash(tree, x, y, canvas) { const it = await show(x, y, flashItems(tree)); if (canvas && canvas.dataset) canvas.dataset.menu = it ? 'flash:' + it.id + ':' + it.label : 'cancel'; return it; }
  window.FlashContextMenu = { zoomFactor, zoom: null, baseDpr: null, showFlash, flashItems, show, showDefault, close, layer, ready, get open() { return !!host; } };
})();
