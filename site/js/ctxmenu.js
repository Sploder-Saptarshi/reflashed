// Windows 7 style context menu for the PPAPI player, built from the vendored, unmodified 7.css (web/vendor/7css/7.scoped.css, MIT).
// Markup follows the 7.css docs: <div class="win7"><ul role="menu" class="can-hover"><li role="menuitem" tabindex="0"><button>..</button></li> ... class "has-divider" on <li> = separator.
// items: [{ id, label, enabled:false, checked:true (radio, with group), group, divider:true (separator after), children:[...] }]
(function () {
  let host = null, closer = null;
  function close() { if (host) { host.remove(); host = null; } if (closer) { closer(); closer = null; } }
  function build(items, pick, top) {
    const ul = document.createElement('ul'); ul.setAttribute('role', 'menu'); if (top) ul.className = 'can-hover';
    for (const it of items) {
      const li = document.createElement('li'); li.setAttribute('role', 'menuitem'); li.tabIndex = 0; if (it.enabled === false) li.setAttribute('aria-disabled', 'true'); if (it.divider) li.classList.add('has-divider');
      if (it.children) { li.setAttribute('aria-haspopup', 'true'); li.append(it.label); li.appendChild(build(it.children, pick, false)); }
      else if (it.group) { const id = 'w7m' + Math.random().toString(36).slice(2), i = document.createElement('input'), l = document.createElement('label'); i.type = 'radio'; i.name = it.group; i.id = id; i.checked = !!it.checked; l.htmlFor = id; l.textContent = it.label; li.append(i, l); li.addEventListener('click', () => pick(it)); }
      else { const b = document.createElement('button'); b.type = 'button'; b.textContent = it.label; li.appendChild(b); li.addEventListener('click', () => pick(it)); }
      li.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); if (!it.children) pick(it); } });
      ul.appendChild(li);
    }
    return ul;
  }
  // show(x, y, items) -> Promise<item|null>; closes on outside click, Esc, blur, resize
  function show(x, y, items) {
    close();
    return new Promise((res) => {
      const w = document.createElement('div'); w.className = 'win7'; w.id = 'flash-ctxmenu'; w.style.cssText = 'position:fixed;z-index:2147483647;left:0;top:0;visibility:hidden';
      let done = false; const fin = (v) => { if (done) return; done = true; close(); res(v); };
      w.appendChild(build(items, (it) => fin(it), true)); document.body.appendChild(w); host = w;
      const r = w.getBoundingClientRect(); w.style.left = Math.max(0, Math.min(x, innerWidth - r.width - 2)) + 'px'; w.style.top = Math.max(0, Math.min(y, innerHeight - r.height - 2)) + 'px'; w.style.visibility = '';
      const out = (e) => { if (!w.contains(e.target)) { fin(null); } }, key = (e) => { if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); fin(null); } };
      const ev = [['pointerdown', out, true], ['contextmenu', (e) => { if (!w.contains(e.target)) fin(null); else e.preventDefault(); }, true], ['keydown', key, true], ['blur', () => fin(null), false], ['resize', () => fin(null), false], ['wheel', () => fin(null), { passive: true }]];
      setTimeout(() => { if (done) return; for (const [n, f, o] of ev) window.addEventListener(n, f, o); }, 0);
      closer = () => { for (const [n, f, o] of ev) window.removeEventListener(n, f, o); }; w.addEventListener('contextmenu', (e) => e.preventDefault());
    });
  }
  window.FlashContextMenu = { show, close, get open() { return !!host; } };
})();
