// The visitor's settings, shared by the background script and the extension's pages. In chrome.storage.sync:
//   enabled      false: the extension does nothing          off   { host: true } sites it leaves alone
//   takeover     open .swf addresses in the extension's own page
//   opts         player options (docs/API.md) the visitor changed; they win over what a page asks for
const Settings = {
  DEFAULTS: { enabled: true, takeover: true, off: {}, opts: {} },
  async get() { return chrome.storage.sync.get(Settings.DEFAULTS); },
  set(o) { return chrome.storage.sync.set(o); },
  async siteOff(host) { const s = await Settings.get(); return !!s.off[host]; },
  async setSite(host, on) { const s = await Settings.get(), off = { ...s.off }; if (on) delete off[host]; else off[host] = true; return Settings.set({ off }); },
  async setOpt(k, v) { const s = await Settings.get(), opts = { ...s.opts }; if (v === undefined || v === null || v === '') delete opts[k]; else opts[k] = v; return Settings.set({ opts }); },
  allowed() { return chrome.permissions.contains({ origins: ['<all_urls>'] }); },
};
if (typeof module !== 'undefined') module.exports = Settings;
