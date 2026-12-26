// The browser's names and numbers of keys, and Flash's.

import { listOf } from '../../../common/list-of';

/** AIR's FlashKey numbers of the keys that type nothing (native/retarget/keyboard_events.py), by KeyboardEvent.key. */
export const FLASH_KEYS: Record<string, number> = {
  ArrowLeft: 1,
  ArrowRight: 2,
  Home: 3,
  End: 4,
  Insert: 5,
  Delete: 6,
  Clear: 7,
  Backspace: 8,
  Enter: 13,
  ArrowUp: 14,
  ArrowDown: 15,
  PageUp: 16,
  PageDown: 17,
  Tab: 18,
  Escape: 19,
  Pause: 22,
  CapsLock: 23,
  NumLock: 24,
  ScrollLock: 25,
  ' ': 32,
  ...Object.fromEntries(listOf(15, (i) => [`F${i + 1}`, 41 + i])),
  Meta: 56,
  ContextMenu: 58,
  Shift: 101,
  Control: 102,
  Alt: 104,
  AltGraph: 104,
};

/** Firefox numbers these keys otherwise than Windows, and so than Flash. */
const FIREFOX_KEY_CODES: Record<number, number> = { 59: 186, 61: 187, 173: 189, 163: 222, 60: 226 };

export const windowsKeyCode = (keyCode: number) => FIREFOX_KEY_CODES[keyCode] ?? keyCode;

/** What a dead key types by itself, without and with Shift: the page is not told, so it is the US layout's. */
export const DEAD_KEYS: Record<number, string> = {
  50: '2@',
  54: '6^',
  186: ';:',
  187: '=+',
  188: ',<',
  189: '-_',
  190: '.>',
  191: '/?',
  192: '`~',
  219: '[{',
  220: '\\|',
  221: ']}',
  222: `'"`,
};
