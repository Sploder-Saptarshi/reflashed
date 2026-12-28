// The layer the context menu and the player's own windows (Settings, About) are in.
//
// The page's styles stay out of them, whatever they say: each is in a shadow tree of its own, with its style
// sheets, and in the browser's top layer (popover) where there is one, so that nothing around it clips, moves,
// fades or covers it either. Only these are in there: the movie's element, its scripting methods and
// ExternalInterface do not go through them.

import sevenCss from '7.css/dist/7.scoped.css';
import { addUiFonts } from '../common/ui-fonts';
import dialogsCss from './dialogs.css';
import { hostId } from './ids';
import windowsCss from './windows.css';

const HOST_CSS = `
:host { all: initial !important; direction: ltr !important; unicode-bidi: isolate !important; display: contents !important;
  -webkit-tap-highlight-color: transparent !important; }
:host::before, :host::after { display: none !important; content: none !important; }
:host(:popover-open) { display: block !important; position: fixed !important; left: 0 !important; top: 0 !important;
  width: 0 !important; height: 0 !important; overflow: visible !important; }`;

const css = [HOST_CSS, sevenCss, dialogsCss, windowsCss].join('\n');

let shared: CSSStyleSheet | null = null;
try {
  shared = new CSSStyleSheet();
  shared.replaceSync(css);
} catch {
  shared = null; // Firefox 100: a <style> in each layer
}

let pictures: Promise<boolean> | null = null;

/** Whether the page lets data: pictures load (the ticks, the X, a list's arrow in the style sheets). */
function picturesAllowed(): Promise<boolean> {
  pictures ??= new Promise((resolve) => {
    const image = document.createElement('img');
    image.onload = () => resolve(true);
    image.onerror = () => resolve(false);
    image.src = 'data:image/gif;base64,R0lGODlhAQABAAAAACwAAAAAAQABAAA=';
  });

  return pictures;
}

/**
 * Puts `el` in a new layer over the page, or in the element `parent` (then not in the top layer). The layer's host
 * element has el's id and "-host"; `el.remove()` takes both away.
 */
export function layer(el: HTMLElement, parent?: Element | null): ShadowRoot {
  addUiFonts();
  const host = document.createElement('reflashed-window');
  const root = host.attachShadow({ mode: 'open' });

  host.id = hostId(el.id);
  if (shared) {
    root.adoptedStyleSheets = [shared];
  } else {
    const style = document.createElement('style');
    style.textContent = css;
    root.append(style);
  }

  root.append(el);
  void picturesAllowed().then((allowed) => {
    if (!allowed) {
      el.classList.add('drawn'); // windows.css draws them then
    }
  });

  (parent || document.documentElement).append(host);
  if (!parent && host.showPopover) {
    try {
      host.popover = 'manual';
      host.showPopover();
    } catch {
      host.removeAttribute('popover');
    }
  }

  el.remove = () => host.remove();
  return root;
}
