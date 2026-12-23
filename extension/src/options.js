const $ = (id) => document.getElementById(id);
const parse = (v) => (v === '' ? undefined : v === 'false' ? false : v === 'true' ? true : /^[\d.]+$/.test(v) ? +v : v);
(async () => {
  const s = await Settings.get();
  $('grant').hidden = await Settings.allowed(); $('allow').onclick = async () => { $('grant').hidden = await chrome.permissions.request({ origins: ['<all_urls>'] }); };
  for (const k of ['enabled', 'takeover']) { $(k).checked = s[k]; $(k).onchange = () => Settings.set({ [k]: $(k).checked }); }
  requestAnimationFrame(() => requestAnimationFrame(() => document.body.classList.add('live')));   // from here on the switches move
  for (const e of document.querySelectorAll('[data-opt]')) {
    const k = e.dataset.opt; e.value = s.opts[k] === undefined ? '' : String(s.opts[k]);
    e.onchange = () => {
      const v = e.value.trim(); let bad = '';
      if (k === 'socketProxy' && v) try { if (!/^wss?:$/.test(new URL(v.replace(/[{}]/g, '')).protocol)) bad = 'The address starts with ws:// or wss://'; } catch (x) { bad = 'This is not an address'; }
      if (e.setCustomValidity) { e.setCustomValidity(bad); e.reportValidity(); } if (!bad) Settings.setOpt(k, parse(v));
    };
  }
  const list = async () => {
    const { off } = await Settings.get(), hosts = Object.keys(off).sort(); $('none').hidden = hosts.length > 0; $('off').textContent = '';
    for (const h of hosts) { const d = document.createElement('div'), t = document.createElement('span'), b = document.createElement('button'); d.className = 'row'; t.textContent = h; b.textContent = 'Switch on'; b.onclick = async () => { await Settings.setSite(h, true); list(); }; d.append(t, b); $('off').append(d); }
  };
  list(); chrome.storage.onChanged.addListener((c) => { if (c.off) list(); });
})();
