// The content script where the browser has none for the page's own world: runs page.js and reflashed.js there itself.
//
// - Firefox before 128: as code where the page's Content-Security-Policy lets it (at once, before the page's own
//   scripts), otherwise as <script> elements, which Firefox lets an extension add to any page.
// - Chrome before 112 (oldchrome.ts): an element with the text does it, whatever the page's policy. The background
//   script refuses page.js on sites where the extension is off, by the site's name after the "?"; no page.js, no
//   player.

const isFirefox = 'cloneInto' in globalThis;

const siteName = () => encodeURIComponent(location.hostname || self.origin.replace(/^.*?:\/\/|:\d+$/g, ''));

function readNow(url: string): string {
  const request = new XMLHttpRequest();
  request.open('GET', url, false);
  request.overrideMimeType('text/plain; charset=utf-8');
  request.send();
  return request.responseText;
}

function addScript(set: (script: HTMLScriptElement) => void): HTMLScriptElement {
  const script = document.createElement('script');
  set(script);
  (document.head || document.documentElement).append(script);
  return script;
}

function run(file: string): void {
  const url = chrome.runtime.getURL(file);
  try {
    const code = readNow(!isFirefox && file === 'page.js' ? `${url}?${siteName()}` : url);
    const text = `${code}\n//# sourceURL=${url}`;
    if (isFirefox) {
      window.eval(text);
    } else {
      addScript((script) => (script.textContent = text)).remove();
    }
  } catch (e) {
    // an empty or sandboxed page may not load ours
    if (!isFirefox || self.origin === 'null') {
      throw e;
    }

    addScript((script) => {
      script.src = url;
      script.async = false;
      script.onload = script.onerror = () => script.remove();
    });
  }
}

try {
  run('page.js');
  run('player/reflashed.js');
} catch {
  // no player on this page
}
