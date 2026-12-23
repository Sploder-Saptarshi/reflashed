// A context menu in the style of Windows 7, built on 7.css (its markup: https://khang-nd.github.io/7.css/) with the
// native menu's measures in windows.css.

import { layer } from './layer';
import { zoomFactor } from './zoom';

export interface MenuItem {
  id?: string;
  label?: string;
  /** Greyed out when false. */
  enabled?: boolean;
  /** The item can have a tick; `group` items are alternatives of each other. */
  check?: boolean;
  group?: string;
  checked?: boolean;
  /** A separator after the item. */
  divider?: boolean;
  children?: MenuItem[];
  /** Nothing but a separator. */
  line?: boolean;
}

type Pick = (item: MenuItem, li: HTMLElement) => void;

const FADE_MS = 260;

let menu: HTMLElement | null = null;
let removeListeners: (() => void) | null = null;

/** Whether the menu is up. */
export const isOpen = () => !!menu;

export function close(): void {
  menu?.remove();
  menu = null;
  removeListeners?.();
  removeListeners = null;
}

function buildItem(item: MenuItem, pick: Pick): HTMLLIElement {
  const li = document.createElement('li');
  if (item.line) {
    li.setAttribute('role', 'separator');
    return li;
  }

  const choose = () => {
    if (item.enabled !== false) {
      pick(item, li);
    }
  };

  li.setAttribute('role', 'menuitem');
  li.tabIndex = 0;
  if (item.enabled === false) {
    li.setAttribute('aria-disabled', 'true');
  }

  if (item.divider) {
    li.classList.add('has-divider');
  }

  if (item.children) {
    li.setAttribute('aria-haspopup', 'true');
    li.append(item.label ?? '', buildList(item.children, pick));
  } else if (item.group || item.check) {
    const input = document.createElement('input');
    const label = document.createElement('label');

    input.type = 'checkbox';
    input.id = 'w7m' + Math.random().toString(36).slice(2);
    input.checked = !!item.checked;
    label.htmlFor = input.id;
    label.textContent = item.label ?? '';
    li.append(input, label);
    li.addEventListener('click', (e) => {
      e.preventDefault();
      choose();
    });
  } else {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = item.label ?? '';
    li.append(button);
    li.addEventListener('click', choose);
  }

  li.addEventListener('keydown', (e) => {
    if (e.key === 'Enter' || e.key === ' ') {
      e.preventDefault();
      if (!item.children) {
        choose();
      }
    }
  });
  return li;
}

function buildList(items: MenuItem[], pick: Pick): HTMLUListElement {
  const ul = document.createElement('ul');
  ul.setAttribute('role', 'menu');
  ul.append(...items.map((item) => buildItem(item, pick)));
  return ul;
}

/** The chosen item stays for a moment and fades away after the menu has gone, as on Windows. */
function fadeOut(li: HTMLElement, from: HTMLElement): void {
  const rect = li.getBoundingClientRect();
  const scale = rect.width / li.offsetWidth || 1;
  const ghost = from.cloneNode(false) as HTMLElement;
  const ul = document.createElement('ul');
  const copy = li.cloneNode(true) as HTMLElement;

  copy.classList.remove('has-divider');
  ul.setAttribute('role', 'menu');
  ul.style.width = li.offsetWidth + 'px';
  ul.append(copy);

  ghost.className = 'win7 picked';
  ghost.id = 'flash-ctxmenu-picked';
  ghost.style.left = rect.left + 'px';
  ghost.style.top = rect.top + 'px';
  ghost.style.transformOrigin = '0 0';
  ghost.style.transform = scale !== 1 ? `scale(${scale})` : '';
  ghost.append(ul);
  layer(ghost);
  setTimeout(() => ghost.remove(), FADE_MS);
}

/**
 * Shows the menu at a point of the window. Resolves with the chosen item, or null when it was closed: a press outside
 * it, Escape, the wheel, the window losing the focus or changing its size.
 */
export function show(x: number, y: number, items: MenuItem[]): Promise<MenuItem | null> {
  close();
  return new Promise((resolve) => {
    let done = false;

    const finish = (item: MenuItem | null) => {
      if (done) {
        return;
      }

      done = true;
      close();
      resolve(item);
    };

    const root = document.createElement('div');
    root.className = 'win7';
    root.id = 'flash-ctxmenu';
    root.style.cssText = 'position:fixed;z-index:2147483647;left:0;top:0;visibility:hidden';

    // the same physical size at any browser zoom
    const zoom = zoomFactor();
    root.dataset.zoom = String(zoom);
    if (zoom !== 1) {
      root.style.transformOrigin = '0 0';
      root.style.transform = `scale(${1 / zoom})`;
    }

    const list = buildList(items, (item, li) => {
      fadeOut(li, root);
      finish(item);
    });

    list.className = 'can-hover';
    root.append(list);
    layer(root);
    menu = root;

    const rect = root.getBoundingClientRect();
    root.style.left = Math.max(0, Math.min(x, innerWidth - rect.width - 2)) + 'px';
    root.style.top = Math.max(0, Math.min(y, innerHeight - rect.height - 2)) + 'px';
    root.style.visibility = '';
    root.addEventListener('contextmenu', (e) => e.preventDefault());

    const cancel = () => finish(null);

    const cancelOutside = (e: Event) => {
      if (!e.composedPath().includes(root)) {
        finish(null);
      }
    };

    const cancelOnEscape = (e: KeyboardEvent) => {
      if (e.key === 'Escape') {
        e.preventDefault();
        e.stopPropagation();
        finish(null);
      }
    };

    // not yet: the press that opened the menu is still on its way
    setTimeout(() => {
      if (done) {
        return;
      }

      const listeners = new AbortController();
      const { signal } = listeners;

      window.addEventListener('pointerdown', cancelOutside, { capture: true, signal });
      window.addEventListener('contextmenu', cancelOutside, { capture: true, signal });
      window.addEventListener('keydown', cancelOnEscape, { capture: true, signal });
      window.addEventListener('blur', cancel, { signal });
      window.addEventListener('resize', cancel, { signal });
      window.addEventListener('wheel', cancel, { passive: true, signal });
      removeListeners = () => listeners.abort();
    });
  });
}
