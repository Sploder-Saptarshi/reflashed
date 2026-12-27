// Where the manager runs the script: most run it in the page's own world. Greasemonkey (Firefox's wrappedJSObject),
// Userscripts for Safari (no unsafeWindow) and Violentmonkey on a page whose policy forbids it run it in one of their
// own.

const hasUnsafeWindow = typeof unsafeWindow !== 'undefined';

/** The page's window, or in a world of its own the script's view of it: the same document and frames. */
export const pageWindow = hasUnsafeWindow ? unsafeWindow : window;

export const apart =
  !!window.wrappedJSObject ||
  !hasUnsafeWindow ||
  (typeof GM_info !== 'undefined' && GM_info.injectInto === 'content');

/** Runs code in the page's world. Without wrappedJSObject a page that forbids inline scripts stops it. */
export function runInPageWorld(code: string): void {
  if (!apart) {
    unsafeWindow.eval(code);
  } else if (window.wrappedJSObject) {
    window.eval(code);
  } else {
    const script = document.createElement('script');
    script.textContent = code;
    document.documentElement.append(script);
    script.remove();
  }
}
