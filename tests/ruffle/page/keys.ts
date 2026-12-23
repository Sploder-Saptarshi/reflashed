// Ruffle's names for keys (its input.json) as browsers have them.

import type { RuffleKey } from '../protocol';

export interface BrowserKey {
  /** KeyboardEvent.key */
  name: string;
  /** KeyboardEvent.keyCode */
  code: number;
  /** KeyboardEvent.location */
  location: number;
}

const enum Location {
  Standard,
  Left,
  Right,
  Numpad,
}

/** Ruffle's name: the key code, and the browser's name if it is another. */
const NAMED: Record<string, [code: number, name?: string]> = {
  ArrowDown: [40],
  ArrowLeft: [37],
  ArrowRight: [39],
  ArrowUp: [38],
  Backspace: [8],
  CapsLock: [20],
  Delete: [46],
  End: [35],
  Enter: [13],
  Escape: [27],
  Home: [36],
  Insert: [45],
  LeftAlt: [18, 'Alt'],
  LeftControl: [17, 'Control'],
  LeftShift: [16, 'Shift'],
  RightControl: [17, 'Control'],
  RightShift: [16, 'Shift'],
  PageDown: [34],
  PageUp: [33],
  Pause: [19],
  ScrollLock: [145],
  NumLock: [144],
  Space: [32, ' '],
  Tab: [9],

  NumpadHome: [36, 'Home'],
  NumpadEnd: [35, 'End'],
  NumpadPageUp: [33, 'PageUp'],
  NumpadPageDown: [34, 'PageDown'],
  NumpadInsert: [45, 'Insert'],
  NumpadDelete: [46, 'Delete'],
  NumpadUp: [38, 'ArrowUp'],
  NumpadDown: [40, 'ArrowDown'],
  NumpadLeft: [37, 'ArrowLeft'],
  NumpadRight: [39, 'ArrowRight'],
};

for (let i = 1; i <= 12; i++) {
  NAMED[`F${i}`] = [111 + i];
}

const NUMPAD_CODES: Record<string, number> = { '*': 106, '+': 107, '-': 109, '.': 110, '/': 111 };

/** The characters of a US keyboard's keys, without and with Shift. */
const PUNCTUATION: [code: number, characters: string][] = [
  [32, ' '],
  [186, ';:'],
  [187, '=+'],
  [188, ',<'],
  [189, '-_'],
  [190, '.>'],
  [191, '/?'],
  [192, '`~'],
  [219, '[{'],
  [220, '\\|'],
  [221, ']}'],
  [222, '\'"'],
];
const SHIFTED_DIGITS = ')!@#$%^&*(';

function codeOfCharacter(character: string): number {
  if (/[a-z0-9]/i.test(character)) {
    return character.toUpperCase().charCodeAt(0);
  }

  const punctuation = PUNCTUATION.find(([, characters]) => characters.includes(character));
  if (punctuation) {
    return punctuation[0];
  }

  const digit = SHIFTED_DIGITS.indexOf(character);
  return digit < 0 ? 0 : '0'.charCodeAt(0) + digit;
}

function locationOf(name: string): Location {
  if (name.startsWith('Left')) {
    return Location.Left;
  }

  if (name.startsWith('Right')) {
    return Location.Right;
  }

  return name.startsWith('Numpad') ? Location.Numpad : Location.Standard;
}

/** Null for a key that browsers do not have. */
export function browserKey(key: RuffleKey): BrowserKey | null {
  if (typeof key === 'string') {
    const known = NAMED[key];
    return known ? { code: known[0], name: known[1] ?? key, location: locationOf(key) } : null;
  }

  if (key.Numpad !== undefined) {
    const code = /\d/.test(key.Numpad) ? 96 + Number(key.Numpad) : NUMPAD_CODES[key.Numpad];
    return { code, name: key.Numpad, location: Location.Numpad };
  }

  return { code: codeOfCharacter(key.Char!), name: key.Char!, location: Location.Standard };
}

/** The keys behind Ruffle's TextControl events: name and modifiers. */
export const TEXT_CONTROLS: Record<string, [key: string, modifiers: number]> = {
  SelectAll: ['a', 2],
  Copy: ['c', 2],
  Paste: ['v', 2],
  Cut: ['x', 2],
  Backspace: ['Backspace', 0],
  Enter: ['Enter', 0],
  Delete: ['Delete', 0],
};

for (const [direction, arrow, edge] of [
  ['Left', 'ArrowLeft', 'Home'],
  ['Right', 'ArrowRight', 'End'],
]) {
  for (const [verb, shift] of [
    ['Move', 0],
    ['Select', 1],
  ] as const) {
    TEXT_CONTROLS[verb + direction] = [arrow, shift];
    TEXT_CONTROLS[`${verb}${direction}Word`] = [arrow, shift | 2];
    TEXT_CONTROLS[`${verb}${direction}Line`] = [edge, shift];
    TEXT_CONTROLS[`${verb}${direction}Document`] = [edge, shift | 2];
  }
}
