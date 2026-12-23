// In a page's frame (page.js, Firefox) the address is JSON with the page's parameters. A movie here must not get the extension's rights: it loads
// by policy.js with the rights of the site it came from, and it has no scripts to call.
// The extension's own page: a movie by its address (player.html#https://...swf, where .swf addresses are sent) or a file from the computer.
const $ = (id) => document.getElementById(id);
let player = null, original = false;
const ready = (async () => {
  const s = await Settings.get(); window.Reflashed = { config: { publicPath: 'player/', polyfills: false, spoofPlugin: false, autoplay: 'on', globalSettings: () => chrome.runtime.openOptionsPage(), allowFullScreen: 'true', allowFullScreenInteractive: 'true', ...s.opts, allowScriptAccess: 'never' } };
  await new Promise((ok, no) => { const e = document.createElement('script'); e.src = 'player/reflashed.js'; e.onload = ok; e.onerror = no; document.body.append(e); });
})();
// fetch() for a movie from `from` (an address, or null for a file of this computer)
const movieFetch = (from) => {
  const sender = { origin: from ? new URL(from).origin : 'null', own: true, tab: { id: 'player' }, documentId: crypto.randomUUID() };
  return async (url, init = {}) => {
    let head = null; const parts = [], body = init.body ? await new Response(init.body).arrayBuffer() : null;
    await Policy.serve({ url: new URL(url, from || undefined).href, method: init.method, headers: { ...init.headers }, body: body && btoa(Array.from(new Uint8Array(body), (c) => String.fromCharCode(c)).join('')) }, sender, (m) => { if (m.b) parts.push(Uint8Array.from(atob(m.b), (c) => c.charCodeAt(0))); else if (m.status !== undefined) head = m; });
    const none = [101, 204, 205, 304].includes(head.status) || init.method === 'HEAD', r = new Response(none ? null : new Blob(parts), { status: head.status, headers: head.headers.filter(([k]) => !/^content-(encoding|length)/i.test(k)) });
    Object.defineProperty(r, 'url', { value: head.url }); return r;
  };
};
const fit = () => { const m = player && player.metadata; if (!m) return; player.style.cssText = original ? `width:${m.w}px;height:${m.h}px` : ''; $('size').textContent = original ? 'Fit the window' : 'Original size'; };
async function show(src, name, address, set = {}, params = {}) {
  await ready; if (player) { player.destroy(); player.remove(); }
  $('drop').hidden = true; $('err').textContent = ''; $('name').textContent = document.title = name;
  const me = player = Reflashed.createPlayer({ ...(address ? { pageUrl: address, baseUrl: address } : {}), ...set, fetch: movieFetch(address) }); $('stage').append(me);
  me.addEventListener('loadedmetadata', fit);
  try { await me.load(src, { params: { ...params, allowscriptaccess: 'never' } }); for (const b of ['size', 'full']) $(b).hidden = false; me.canvas.focus(); } catch (e) { /* the player shows it */ }
}
async function file(f) { if (f) show({ bytes: new Uint8Array(await f.arrayBuffer()), name: f.name, url: 'file:///' + encodeURIComponent(f.name) }, f.name); }
async function address() {
  let u = location.href.split('#').slice(1).join('#'), f = {}; if (!u) return;
  if (/^(%7B|\{)/i.test(u)) { try { f = JSON.parse(decodeURIComponent(u)); } catch (e) { return; } u = String(f.url); document.body.classList.add('frame'); $('drop').hidden = true; }
  try {
    const url = new URL(u); if (!/^https?:$/.test(url.protocol)) throw new Error('only http and https addresses open here');
    const r = await fetch(url, { credentials: 'include' }); if (!r.ok) throw new Error('the site answers with error ' + r.status);
    const bytes = new Uint8Array(await r.arrayBuffer()); if (!/^[FCZ]WS/.test(String.fromCharCode(...bytes.subarray(0, 3)))) throw new Error('this is not a Flash movie');
    const name = decodeURIComponent(url.pathname.split('/').pop()) || url.hostname; await show({ bytes, name, url: url.href }, name, url.href, f.set, f.params);
  } catch (e) { $('drop').hidden = false; $('err').textContent = u + ': ' + e.message; }
}
$('pick').onclick = () => $('file').click(); $('file').onchange = (e) => { file(e.target.files[0]); e.target.value = ''; };
$('size').onclick = () => { original = !original; fit(); }; $('full').onclick = () => player && player.requestFullscreen();
addEventListener('dragover', (e) => e.preventDefault()); addEventListener('drop', (e) => { e.preventDefault(); file(e.dataTransfer.files[0]); });
addEventListener('hashchange', address); address();
