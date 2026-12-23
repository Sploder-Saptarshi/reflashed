// Firefox before 128 has no content scripts in the page's own world: this one, in the extension's, runs page.js and reflashed.js there. As code
// where the page's Content-Security-Policy lets it (at once, before the page's own scripts), otherwise as <script> elements, which Firefox
// lets an extension add to any page. In old Chrome (oldchrome.js) an element with the text does it, whatever the page's policy; no page.js, no player.
(() => {
  const old = typeof cloneInto !== 'function';
  for (const n of ['page.js', 'player/reflashed.js']) {
    const url = chrome.runtime.getURL(n);
    try { const r = new XMLHttpRequest(); r.open('GET', old && n === 'page.js' ? url + '?' + encodeURIComponent(location.hostname || self.origin.replace(/^.*?:\/\/|:\d+$/g, '')) : url, false); r.overrideMimeType('text/plain; charset=utf-8'); r.send(); const t = r.responseText + '\n//# sourceURL=' + url;
      if (old) { const s = document.createElement('script'); s.textContent = t; (document.head || document.documentElement).append(s); s.remove(); } else window.eval(t); }
    catch (e) { if (old || self.origin === 'null') return;   // an empty or sandboxed page may not load ours
      const s = document.createElement('script'); s.src = url; s.async = false; s.onload = s.onerror = () => s.remove(); (document.head || document.documentElement).append(s);
    }
  }
})();
