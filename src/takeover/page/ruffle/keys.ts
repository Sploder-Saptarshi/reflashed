// Keys that a page's script makes (its own touch controls, a pad): Ruffle hears them anywhere in the page, when it has
// the focus. So do our players on pages that use Ruffle, and only there: Flash gets the visitor's own keys alone.

import { page } from './config';
import type { RufflePlayer } from './player';

/** Flash's key codes by KeyboardEvent.code, without Left and Right, or .key. */
const KEY_CODES: Record<string, number> = {
  Backspace: 8,
  Tab: 9,
  Enter: 13,
  Shift: 16,
  Control: 17,
  Alt: 18,
  CapsLock: 20,
  Escape: 27,
  ' ': 32,
  Space: 32,
  PageUp: 33,
  PageDown: 34,
  End: 35,
  Home: 36,
  ArrowLeft: 37,
  ArrowUp: 38,
  ArrowRight: 39,
  ArrowDown: 40,
  Insert: 45,
  Delete: 46,
};
const NUMPAD_0 = 96;

function keyCodeOf(e: KeyboardEvent): number {
  const code = e.code || '';
  const key = e.key || '';
  const known = e.keyCode || KEY_CODES[code] || KEY_CODES[code.replace(/(Left|Right)$/, '')];
  if (known) {
    return known;
  }

  if (/^Key[A-Z]$/.test(code)) {
    return code.charCodeAt(3);
  }

  if (/^Digit\d$/.test(code)) {
    return code.charCodeAt(5);
  }

  if (/^Numpad\d$/.test(code)) {
    return NUMPAD_0 + Number(code[6]);
  }

  return KEY_CODES[key] || (/^[a-z0-9]$/i.test(key) ? key.toUpperCase().charCodeAt(0) : 0);
}

const playerOf = (e: Event) =>
  e.composedPath().find((node) => {
    const player = node as Partial<RufflePlayer>;
    return player?._reload && player.ruffle;
  }) as unknown as RufflePlayer | undefined;

const isPlayersCanvas = (node: EventTarget) =>
  (node as Element)?.localName === 'canvas' && !!((node as Element).getRootNode() as ShadowRoot).host;

export function hearMadeKeys(players: () => RufflePlayer[]): void {
  /** The player that was last clicked or focused. */
  let lastPlayer: RufflePlayer | null = null;
  document.addEventListener(
    'pointerdown',
    (e) => {
      lastPlayer = playerOf(e) ?? null;
      // the browser gives the focus for the visitor's clicks only
      if (lastPlayer && !e.isTrusted && page.usesRuffle) {
        lastPlayer.focus();
      }
    },
    true,
  );
  document.addEventListener(
    'focusin',
    (e) => (lastPlayer = playerOf(e) ?? (e.isTrusted ? null : lastPlayer)),
    true,
  );

  const target = (e: Event) => {
    const running = players().filter((player) => player.isConnected && player.instance);
    return playerOf(e) || (lastPlayer?.isConnected ? lastPlayer : running.length === 1 ? running[0] : null);
  };

  const onKey = (e: KeyboardEvent) => {
    if (e.isTrusted || !page.usesRuffle || e.composedPath().some(isPlayersCanvas)) {
      return;
    }

    const key = e.key && e.key !== 'Unidentified' ? e.key : '';
    target(e)?.instance?.player.press(e.type === 'keydown', key, keyCodeOf(e));
  };

  window.addEventListener('keydown', onKey);
  window.addEventListener('keyup', onKey);
}
