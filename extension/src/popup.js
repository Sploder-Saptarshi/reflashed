const $ = (id) => document.getElementById(id);
(async () => {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true }), s = await Settings.get();
  let host = ''; try { const u = new URL(tab.url); if (/^https?:$/.test(u.protocol)) host = u.hostname; } catch (e) { /* no address */ }
  $('grant').hidden = await Settings.allowed(); $('allow').onclick = () => { chrome.permissions.request({ origins: ['<all_urls>'] }); window.close(); };
  $('on').checked = s.enabled; $('host').textContent = host || 'not a web page'; $('site').checked = !!host && !s.off[host]; $('site').disabled = !host || !s.enabled;
  requestAnimationFrame(() => requestAnimationFrame(() => document.body.classList.add('live')));   // from here on the switches move
  const changed = () => { $('reload').hidden = !host; };
  $('on').onchange = async () => { await Settings.set({ enabled: $('on').checked }); $('site').disabled = !host || !$('on').checked; changed(); };
  $('site').onchange = async () => { await Settings.setSite(host, $('site').checked); changed(); };
  $('again').onclick = () => { chrome.tabs.reload(tab.id); window.close(); };
  $('open').onclick = () => { chrome.tabs.create({ url: chrome.runtime.getURL('player.html') }); window.close(); };
  $('options').onclick = () => { chrome.runtime.openOptionsPage(); window.close(); };
  let n = 0, err = 0, there = false;
  if (host) try {
    const main = chrome.scripting.ExecutionWorld && chrome.scripting.ExecutionWorld.MAIN ? { world: 'MAIN' } : {};   // Firefox before 128: through wrappedJSObject
    const r = await chrome.scripting.executeScript({ target: { tabId: tab.id, allFrames: true }, ...main, func: () => { const f = (window.wrappedJSObject || window).Reflashed; return f && f.players ? { n: f.players.filter((p) => p.isConnected).length, err: f.players.filter((p) => p.isConnected && p.state === 'error').length } : null; } });
    for (const { result } of r) if (result) { there = true; n += result.n; err += result.err; }
  } catch (e) { /* the browser's own pages */ }
  $('status').textContent = !s.enabled ? 'Switched off.' : !host ? 'This page can’t have Flash movies.' : s.off[host] ? 'Switched off on this site.' : !there ? 'Not running here. Reload the page if you have just installed the extension.'
    : !n ? 'No Flash movies on this page.' : `${n === 1 ? 'One Flash movie' : n + ' Flash movies'} on this page` + (err ? `, ${err} could not be loaded.` : '.');
})();
