// The names of Ruffle's elements, which pages style and look for.

import type { ReflashedPlayer } from '../../../element/player-element';
import { Reflashed } from '../global';
import { page } from './config';
import { load, type RufflePlayer } from './player';

type RuffleTag = 'ruffle-player' | 'ruffle-embed' | 'ruffle-object';

/** What the elements that stand for the page's own say they are. */
const NODE_NAMES: Partial<Record<string, string>> = { 'ruffle-embed': 'EMBED', 'ruffle-object': 'OBJECT' };

const defined = new Set<string>();

/** The tag, defined; ours if a copy of Ruffle has it. */
function tagName(tag: RuffleTag): string {
  if (!defined.has(tag)) {
    if (customElements.get(tag)) {
      return Reflashed.TAG;
    }

    customElements.define(tag, makeElement(NODE_NAMES[tag]));
    defined.add(tag);
  }

  return tag;
}

function makeElement(nodeName?: string): CustomElementConstructor {
  const Player = customElements.get(Reflashed.TAG) as typeof ReflashedPlayer;
  return class extends Player {
    get nodeName() {
      return nodeName || super.nodeName;
    }

    connectedCallback() {
      super.connectedCallback();
      if (nodeName) {
        setTimeout(() => this._playOwn());
      }
    }

    /** Written in the page itself: Ruffle plays it as soon as the tag is known. */
    _playOwn() {
      if (this.isConnected && !this.original && !this._given && this.state === 'idle') {
        this._playMarkup();
      }
    }
  };
}

/** A web page's own reflashed.js; not the one of the extension's that legacy.ts may add as an element. */
const OWN_COPY = /^(https?|file):.*\/reflashed\.js($|[?#])/;

/**
 * The tag of the element that takes the place of a page's <object> or <embed>. Ruffle's, because a page may only show
 * later that it was made for Ruffle. But where the page has our player itself and has not asked for Ruffle, its
 * scripts look for ours, which is what they find without the extension.
 */
export function replacementTag(localName: string): string {
  const own = [...document.scripts].some(({ src }) => OWN_COPY.test(src));
  return own && !page.usesRuffle ? Reflashed.TAG : tagName(`ruffle-${localName}` as RuffleTag);
}

/** A player for a page's script, with Ruffle's load(). */
export function createRufflePlayer(): HTMLElement {
  // defines our element, if nothing has yet
  Reflashed.createPlayer();

  const element = document.createElement(tagName('ruffle-player'));
  const player = element as unknown as RufflePlayer;
  return Object.assign(element, { load: (source: Parameters<typeof load>[1]) => load(player, source) });
}
