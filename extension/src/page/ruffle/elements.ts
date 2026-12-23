// The names of Ruffle's elements, which pages style and look for: always for a player that a script made, and for the
// page's movies where the page knows Ruffle.

import type { ReflashedPlayer } from '../../../../src/element/player-element';
import { errorText } from '../../messages';
import { Reflashed } from '../global';
import { applyPageConfig, page } from './config';
import { load, type RufflePlayer } from './player';

type RuffleTag = 'ruffle-player' | 'ruffle-embed' | 'ruffle-object';

/** What the elements that stand for the page's own say they are. */
const NODE_NAMES: Partial<Record<string, string>> = { 'ruffle-embed': 'EMBED', 'ruffle-object': 'OBJECT' };

/** Attributes of one written in the page. */
const PARAMS = [
  'flashvars',
  'base',
  'scale',
  'salign',
  'wmode',
  'quality',
  'bgcolor',
  'allowscriptaccess',
  'menu',
];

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
      const address = this.getAttribute('src') || this.getAttribute('data');
      if (!address || !this.isConnected || this._given || this.state !== 'idle') {
        return;
      }

      const present = PARAMS.filter((name) => this.hasAttribute(name));
      this.params = Object.fromEntries(present.map((name) => [name, this.getAttribute(name)!]));

      const { base } = this.params;
      const swfBase = base ? new URL(base, document.baseURI).href : undefined;
      this.load(new URL(address, document.baseURI).href, { swfBase }).catch((e) =>
        console.info('[Reflashed] ' + errorText(e)),
      );
    }
  };
}

/** The tag of the element that takes the place of a page's <object> or <embed>. */
export function replacementTag(localName: string): string {
  page.usesRuffle ||= !!document.querySelector('script[src*="ruffle" i]');
  if (!page.usesRuffle) {
    return Reflashed.TAG;
  }

  applyPageConfig();
  return tagName(`ruffle-${localName}` as RuffleTag);
}

/** A player for a page's script, with Ruffle's load(). */
export function createRufflePlayer(): HTMLElement {
  // defines our element, if nothing has yet
  Reflashed.createPlayer();

  const element = document.createElement(tagName('ruffle-player'));
  const player = element as unknown as RufflePlayer;
  return Object.assign(element, { load: (source: Parameters<typeof load>[1]) => load(player, source) });
}
