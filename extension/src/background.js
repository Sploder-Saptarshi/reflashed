// Background: puts the content scripts on the pages (none where the visitor switched the extension off), injects the player when a page
// has a movie, sends .swf addresses to the player page, and fetches for movies what the page itself may not read.
if (typeof importScripts === 'function') importScripts('settings.js', 'policy.js');   // Chrome's service worker; Firefox lists them in the manifest

// Sites that take a browser with a Flash plug-in for an old or automated one and refuse to work (found by Ruffle's users: the list in its
// extension's manifest)
const LEAVE_ALONE = ['https://sso.godaddy.com/*', 'https://authentication.td.com/*', 'https://*.twitch.tv/*', 'https://*.twitchcdn.net/*', 'https://*.ext-twitch.tv/*',
  'https://*.jtvnw.net/*', 'https://*.ttvnw.net/*', 'https://*.live-video.net/*', 'https://www.tuxedocomputers.com/*', 'https://*.taobao.com/*', 'https://*.time4learning.com/*',
  'https://*.edgenuity.com/*', 'https://www.chewy.com/*', 'https://*.duosecurity.com/*', 'https://*.tiktok.com/*', 'https://kick.com/*', 'https://*.dhl.com/*', 'https://*.dhl.de/*',
  'https://mydhl.express.dhl/*', 'https://*.costco.com/*', 'https://*.costco.ca/*', 'https://*.costco.co.uk/*'];

const MAIN = !!(chrome.scripting.ExecutionWorld && chrome.scripting.ExecutionWorld.MAIN);   // Firefox before 128 can't run scripts in the page's world: legacy.js

let queue = Promise.resolve();   // one change at a time
const apply = () => (queue = queue.then(applyNow, applyNow));
async function applyNow() {
  const s = await Settings.get();
  const ids = (await chrome.scripting.getRegisteredContentScripts()).map((c) => c.id);
  if (ids.length) await chrome.scripting.unregisterContentScripts({ ids });
  if (s.enabled) {
    const excludeMatches = LEAVE_ALONE.concat(Object.keys(s.off).map((h) => `*://${h}/*`));
    const base = { matches: ['<all_urls>'], excludeMatches, allFrames: true, runAt: 'document_start', persistAcrossSessions: true };
    const scripts = [{ ...base, id: 'bridge', js: ['bridge.js'] }, MAIN ? { ...base, id: 'page', js: ['page.js', 'player/reflashed.js'], world: 'MAIN' } : { ...base, id: 'page', js: ['legacy.js'] }];
    try { await chrome.scripting.registerContentScripts(scripts.map((c) => ({ ...c, matchOriginAsFallback: true }))); }   // srcdoc and blob: frames too
    catch (e) { await chrome.scripting.registerContentScripts(scripts); }   // Firefox, Chrome before 119
  }
  await takeover(s.enabled && s.takeover);
}

// ---- a .swf in the address bar opens in player.html
async function takeover(on) {
  const dnr = chrome.declarativeNetRequest; if (!dnr) return;
  const redirect = { type: 'redirect', redirect: { regexSubstitution: chrome.runtime.getURL('player.html') + '#\\0' } }, main = { resourceTypes: ['main_frame'] };
  const FLASH = ['application/x-shockwave-flash', 'application/futuresplash', 'application/x-shockwave-flash2-preview', 'application/vnd.adobe.flash.movie'];
  const named = '^https?://[^?#]+\\.(swf|spl)([?#].*)?$', remove = { removeRuleIds: [1, 2, 3] };
  if (!on) return dnr.updateDynamicRules(remove);
  try {   // Chrome 128: by the answer's type, whatever the address looks like; an .swf address that answers with a page stays a page
    if (!(await headerRules())) throw new Error('no header conditions');
    await dnr.updateDynamicRules({ ...remove, addRules: [
      { id: 1, action: redirect, condition: { ...main, regexFilter: '^https?://.*', responseHeaders: [{ header: 'content-type', values: FLASH }] } },
      { id: 2, action: redirect, condition: { ...main, regexFilter: named, responseHeaders: [{ header: 'content-type', values: ['application/octet-stream', 'application/binary-stream', 'binary/octet-stream', ''] }] } },
      { id: 3, action: redirect, condition: { ...main, regexFilter: named, excludedResponseHeaders: [{ header: 'content-type' }] } }] });
  } catch (e) {
    await dnr.updateDynamicRules({ ...remove, addRules: [{ id: 1, action: redirect, condition: { ...main, regexFilter: '^https?://[^?#:]+(:[0-9]+)?/[^?#:]*\\.(swf|spl)([?#].*)?$' } }] });   // no ":" in the path: a wiki's File:movie.swf is a page
  }
}
// a browser that knows the condition refuses an empty list of headers; one that doesn't refuses or ignores the whole key
async function headerRules() {
  const dnr = chrome.declarativeNetRequest, rule = (h) => ({ removeRuleIds: [9], addRules: [{ id: 9, action: { type: 'allow' }, condition: { urlFilter: '|http://reflashed.invalid/', responseHeaders: h } }] });
  try { await dnr.updateDynamicRules(rule([{ header: 'x-any' }])); } catch (e) { return false; }
  try { await dnr.updateDynamicRules(rule([])); return false; } catch (e) { return true; } finally { await dnr.updateDynamicRules({ removeRuleIds: [9] }); }
}

chrome.runtime.onInstalled.addListener(async (d) => { await apply(); if (d.reason === 'install' && !(await Settings.allowed())) chrome.tabs.create({ url: 'options.html#welcome' }); });
chrome.runtime.onStartup.addListener(apply);
chrome.storage.onChanged.addListener((c, area) => { if (area === 'sync' && (c.enabled || c.off || c.takeover)) apply(); });
chrome.permissions.onAdded.addListener(apply);

// ---- for the content scripts
const SCRIPTS = ['ctxmenu.js', 'swfsize.js', 'gles2.js', 'air/airgl.js', 'air/airglyphs.js', 'air/airsettings.js', 'air/aircapture.js', 'air/airhost.js', 'air/airplayer.js'].map((n) => 'player/js/' + n);
chrome.runtime.onMessage.addListener((m, sender, answer) => {
  if (sender.id !== chrome.runtime.id || !m || !sender.tab) return;
  if (m.t === 'options') { Promise.resolve(chrome.runtime.openOptionsPage()).then(() => answer({ ok: true }), (e) => answer({ error: e.message })); return true; }
  if (m.t === 'player') {
    const target = { tabId: sender.tab.id, frameIds: [sender.frameId] };
    // Chrome on a busy computer fails now and then to read one of the files; nothing has run then, so once more
    const inject = async () => MAIN && chrome.scripting.executeScript({ target, world: 'MAIN', injectImmediately: true, files: SCRIPTS });
    Promise.all([chrome.scripting.insertCSS({ target, files: ['player/js/vendor/7css/7.scoped.css', 'player/js/ctxmenu.css'] }).catch(() => {}),
      inject().catch((e) => { if (!/Could not load file/.test(e.message)) throw e; return inject(); })]).then(() => answer(MAIN ? { ok: true } : { scripts: SCRIPTS }), (e) => answer({ error: e.message }));
    return true;
  }
});
chrome.runtime.onConnect.addListener((port) => {   // one request each: { url, method, headers, body, swfOrigin } -> { status, url, headers }, base64 pieces, { end } or { error }
  if (port.name !== 'fetch' || port.sender.id !== chrome.runtime.id) return;
  port.onMessage.addListener((q) => Policy.serve(q, q.opaque ? { ...port.sender, origin: 'null' } : port.sender, (m) => { try { port.postMessage(m); } catch (e) { /* the page has gone */ } }).catch((e) => { try { port.postMessage({ error: String(e.message || e) }); } catch (_) { /* gone */ } }));
});
