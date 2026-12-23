// Chrome 95 to 111, first in the background page, the extension's pages and the content scripts of the package for old Chrome (a version 2
// manifest: these versions let a version 3 extension run no WebAssembly of its own, or have no scripts for the page's world). Gives them
// the calls the other files use: promises, chrome.scripting, chrome.storage.session.
(() => {
  const promised = (o, ...names) => { for (const n of names) if (o && o[n]) { const f = o[n].bind(o);
    o[n] = (...a) => new Promise((ok, no) => f(...a, (r) => { const e = chrome.runtime.lastError; if (e) no(new Error(e.message)); else ok(r); })); } };
  promised(chrome.storage && chrome.storage.sync, 'get', 'set', 'remove'); promised(chrome.runtime, 'sendMessage', 'openOptionsPage');
  promised(chrome.permissions, 'contains', 'request'); promised(chrome.tabs, 'query', 'create', 'executeScript'); promised(chrome.declarativeNetRequest, 'updateDynamicRules');
  if (!chrome.tabs) return;   // a content script
  const mem = {}; Object.defineProperty(chrome.storage, 'session', { configurable: true, value: { get: async (d) => ({ ...d, ...Object.fromEntries(Object.keys(d).filter((k) => k in mem).map((k) => [k, mem[k]])) }), set: async (o) => { Object.assign(mem, o); } } });
  chrome.scripting = {
    getRegisteredContentScripts: async () => [], unregisterContentScripts: async () => {}, registerContentScripts: async () => {},   // they are in the manifest
    executeScript: async ({ target, func }) => (await chrome.tabs.executeScript(target.tabId, { allFrames: true, code: `(() => { const s = document.createElement('script'), D = document.documentElement; s.textContent = ${JSON.stringify(`document.currentScript.dataset.r = JSON.stringify((${func})())`)}; D.append(s); s.remove(); return JSON.parse(s.dataset.r || 'null'); })()` })).map((result) => ({ result })),
  };
  // Manifest scripts run on every page. legacy.js asks for page.js at once, with its site: refused where the extension is off
  if (!chrome.webRequest || location.pathname !== '/_generated_background_page.html') return;
  let off = JSON.parse(localStorage.off || '{"enabled":true,"off":{}}');   // storage.sync answers later than the first pages ask
  const read = async () => { const s = await Settings.get(); off = { enabled: s.enabled, off: s.off }; localStorage.off = JSON.stringify(off); };
  chrome.webRequest.onBeforeRequest.addListener((d) => ({ cancel: !off.enabled || !!off.off[decodeURIComponent(d.url.split('?')[1] || '')] }), { urls: [chrome.runtime.getURL('page.js') + '*'] }, ['blocking']);
  chrome.storage.onChanged.addListener(read); setTimeout(read);
})();
