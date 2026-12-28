// The ways in which pages get at their movie, besides its id: they were made for an <object> or <embed>, and have to find
// the player that took its place.

import { FlashPluginElement } from '../flash-api';
import { TAG } from '../options/config';
import type { ReflashedPlayer } from '../player-element';

/** The names that our players have; a Ruffle's elements have them too. */
const PLAYERS = `${TAG},ruffle-embed,ruffle-object`;

/** Ours only: a Ruffle looks for <object>s this way, and would take its own for more of them, without end. */
const playersIn = (root: ParentNode, nodeName: string) => {
  const Player = customElements.get(TAG)!;
  return [...root.querySelectorAll(PLAYERS)].filter(
    (player) => player instanceof Player && player.nodeName === nodeName,
  );
};

/** An index as a property name. */
const asIndex = (key: string | symbol) => (typeof key === 'string' && /^\d+$/.test(key) ? +key : null);

/**
 * The browser's collection of elements together with the players that stand for such elements, in the order of the
 * document. It is as live as the browser's.
 */
function withPlayers(root: ParentNode, nodeName: string, native: HTMLCollection): HTMLCollection {
  const list = (): Element[] => {
    const players = playersIn(root, nodeName);
    if (!players.length) {
      return [...native];
    }

    const isAfter = (a: Element, b: Element) =>
      a.compareDocumentPosition(b) & root.DOCUMENT_POSITION_FOLLOWING ? -1 : 1;
    return [...native, ...players].sort(isAfter);
  };

  const byName = (name: string) =>
    (name && list().find((el) => el.id === name || el.getAttribute('name') === name)) || null;

  // the prototype's own members work on the browser's collections only
  const members = Object.create(HTMLCollection.prototype) as Record<string | symbol, unknown>;
  Object.defineProperties(members, {
    length: { enumerable: true, configurable: true, get: () => list().length },
    item: {
      enumerable: true,
      configurable: true,
      writable: true,
      value: (i: number) => list()[i >>> 0] ?? null,
    },
    namedItem: { enumerable: true, configurable: true, writable: true, value: byName },
    [Symbol.iterator]: { configurable: true, writable: true, value: () => list()[Symbol.iterator]() },
  });

  return new Proxy(members, {
    get(target, key) {
      const index = asIndex(key);
      if (index !== null) {
        return list()[index];
      }

      return key in target || typeof key === 'symbol' ? target[key] : (byName(key) ?? undefined);
    },
    has(target, key) {
      const index = asIndex(key);
      return index !== null
        ? index < list().length
        : key in target || (typeof key === 'string' && !!byName(key));
    },
    ownKeys: () => list().map((_, i) => String(i)),
    getOwnPropertyDescriptor(_target, key) {
      const index = asIndex(key);
      const value = index === null ? undefined : list()[index];
      return value && { value, enumerable: true, configurable: true, writable: false };
    },
    // the browser's cannot be changed either
    set: () => true,
  }) as unknown as HTMLCollection;
}

/** document.embeds, document.plugins and getElementsByTagName('object' or 'embed') have the players too. */
export function patchCollections(): void {
  for (const name of ['embeds', 'plugins'] as const) {
    const native = Object.getOwnPropertyDescriptor(Document.prototype, name);
    if (!native?.get || !native.configurable) {
      continue;
    }

    const known = new WeakMap<Document, HTMLCollection>();
    Object.defineProperty(Document.prototype, name, {
      ...native,
      get(this: Document) {
        let embeds = known.get(this);
        if (!embeds) {
          embeds = withPlayers(this, 'EMBED', native.get!.call(this) as HTMLCollection);
          known.set(this, embeds);
        }

        return embeds;
      },
    });
  }

  // Element by way of HTMLElement: old libraries have an Element of their own
  for (const prototype of [Document.prototype, Object.getPrototypeOf(HTMLElement.prototype) as Element]) {
    const native = prototype.getElementsByTagName as (name: string) => HTMLCollection;
    const getElementsByTagName = function (this: Document | Element, name: string) {
      const found = native.call(this, name);
      // not in XML that a script has read
      const isPages = this === document || (this as Element).ownerDocument === document;
      return isPages && /^(?:object|embed)$/i.test(name)
        ? withPlayers(this, name.toUpperCase(), found)
        : found;
    };

    prototype.getElementsByTagName = getElementsByTagName;
  }
}

/** The first player with the name, which is what the browser would find for it. */
const playerNamed = (name: string) => {
  const find = (selector: string) =>
    [...document.querySelectorAll(selector)].find(
      (el) => el.getAttribute('name') === name || (el.nodeName === 'OBJECT' && el.id === name),
    );
  // the page's own again, where we have stood aside
  return find(PLAYERS) ?? find('object,embed');
};

/**
 * document.name and window.name: browsers have such properties for an <embed> or <object>, but not for our element. As
 * theirs, they give way to a variable of the page. Called once the player is in the page.
 */
export function answerToName(player: ReflashedPlayer): void {
  const names = [player.getAttribute('name'), player.nodeName === 'OBJECT' ? player.id : null];
  for (const name of new Set(names)) {
    for (const [scope, { prototype }] of [
      [document, HTMLDocument],
      [window, Window],
    ] as const) {
      if (!name || name in scope) {
        continue;
      }

      Object.defineProperty(prototype, name, {
        configurable: true,
        get: () => playerNamed(name),
        set(this: object, value: unknown) {
          Object.defineProperty(this, name, { value, configurable: true, enumerable: true, writable: true });
        },
      });
    }
  }
}

/** What a script finds of the plug-in on its element: not the attributes, which an <object> has itself. */
const PLUGIN_MEMBERS = Object.getOwnPropertyNames(FlashPluginElement.prototype).filter(
  (name) => !/^(?:_|constructor$|width$|height$|src$|data$)/.test(name),
);

/**
 * An <object> for Internet Explorer around the <embed> that we replaced stays in the page, often with the id. A script
 * that finds it gets the methods of the movie.
 */
export function answerFor(outer: HTMLElement, player: ReflashedPlayer): () => void {
  const members = player as unknown as Record<string, unknown>;
  const answered = new Set<string>();
  const forward = (name: string) => {
    answered.add(name);
    Object.defineProperty(outer, name, {
      configurable: true,
      get() {
        const member = members[name];
        return typeof member === 'function' ? (member.bind(player) as unknown) : member;
      },
      set(value: unknown) {
        members[name] = value;
      },
    });
  };

  PLUGIN_MEMBERS.forEach(forward);
  player.addEventListener('reflashed-callback', (e) => {
    forward((e as CustomEvent<{ name: string }>).detail.name);
  });
  return () => answered.forEach((name) => delete (outer as unknown as Record<string, unknown>)[name]);
}
