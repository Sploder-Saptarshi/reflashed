// Firefox before 128 has no content scripts in the page's own world: this one, in the extension's, runs page.js and reflashed.js there. As code
// where the page's Content-Security-Policy lets it (at once, before the page's own scripts), otherwise as <script> elements, which Firefox
// lets an extension add to any page.
(() => {
  for (const n of ['page.js', 'player/reflashed.js']) {
    const url = chrome.runtime.getURL(n);
    try { const r = new XMLHttpRequest(); r.open('GET', url, false); r.overrideMimeType('text/plain; charset=utf-8'); r.send(); window.eval(r.responseText + '\n//# sourceURL=' + url); }
    catch (e) { if (self.origin === 'null') return;   // an empty or sandboxed page may not load ours
      const s = document.createElement('script'); s.src = url; s.async = false; s.onload = s.onerror = () => s.remove(); (document.head || document.documentElement).append(s);
    }
  }
})();
