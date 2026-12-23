// Keyboard, mouse and the like. Everything waits in one queue, in the order it happened, for the next frame.

import type { HostContext, HostImports } from '../context';
import { DEAD_KEYS, FLASH_KEYS, windowsKeyCode } from './key-codes';
import type { Menu } from './menu';

/** Bits of the modifiers. */
export const Modifier = { Shift: 1, Control: 2, Alt: 4 } as const;
const ALL_MODIFIERS = 7;

// reflashed_key's flags; the modifiers go in from bit 3 on, the key's location from 6, its Windows code from 8
const KEY_DOWN = 1;
const KEY_UP = 2;
const KEY_IS_TEXT = 1 << 16;
const KEY_IS_DEAD = 1 << 17;
const MODIFIERS_SHIFT = 3;
const LOCATION_SHIFT = 6;
const KEY_CODE_SHIFT = 8;

/** The key code of a key that an input method took. */
const INPUT_METHOD = 229;

/** reflashed_mouse's events. */
export const MouseEventType = {
  Move: 0,
  LeftDown: 1,
  LeftUp: 2,
  RightDown: 3,
  RightUp: 4,
  MiddleDown: 5,
  MiddleUp: 6,
  /** The buttons are then the lines, up positive. */
  Wheel: 7,
  Leave: 8,
} as const;

/** Key.isDown's codes of the mouse buttons, in the order of MouseEventType. */
const BUTTON_KEY_CODES = [1, 2, 4];

type InputEvent =
  | { kind: 'key'; code: number; isSpecial: boolean; flags: number }
  /** code null: every key. */
  | { kind: 'keyState'; code: number | null; isDown: boolean }
  | { kind: 'lock'; code: number; isOn: boolean }
  | { kind: 'focus'; isOn: boolean }
  | { kind: 'resize'; screen: [width: number, height: number, scale: number] }
  | {
      kind: 'mouse';
      type: number;
      x: number;
      y: number;
      buttons: number;
      onMenu?: (menu: Menu | null) => void;
    };

/** A function of the player to call. */
export type PlayerCall = [name: string, ...args: number[]];

const isSurrogatePair = (key: string) => /^[\ud800-\udbff][\udc00-\udfff]$/.test(key);

export function createInput({ memory, options }: HostContext, readMenu: () => Menu | null) {
  const queue: InputEvent[] = [];
  /** Key codes held now (Key.isDown, platform/page/key_state.c). */
  const down = new Set<number>();
  /** Key.isToggled: each press flips it, for every key, as Windows' GetKeyState. */
  const toggled = new Set<number>();

  /** Text that no key of its own typed (an input method, characters outside the BMP): as Windows' WM_CHAR. */
  const text = (typed: string, modifiers = 0) => {
    for (let i = 0; i < typed.length; i++) {
      const flags = KEY_DOWN | KEY_IS_TEXT | ((modifiers & ALL_MODIFIERS) << MODIFIERS_SHIFT);
      queue.push({ kind: 'key', code: typed.charCodeAt(i), isSpecial: false, flags });
    }
  };

  const deadKey = (isDown: boolean, modifiers: number, keyCode: number): boolean => {
    if (!keyCode) {
      return false;
    }

    const hasShift = modifiers & Modifier.Shift;
    const typed = DEAD_KEYS[keyCode]?.charCodeAt(hasShift);
    // a letter: small without Shift
    const letter = hasShift || keyCode < 65 ? keyCode : keyCode + 32;

    queue.push({
      kind: 'key',
      code: typed ?? letter,
      isSpecial: false,
      flags:
        (isDown ? KEY_DOWN | KEY_IS_DEAD : KEY_UP) |
        ((modifiers & ALL_MODIFIERS) << MODIFIERS_SHIFT) |
        (keyCode << KEY_CODE_SHIFT),
    });
    return true;
  };

  /**
   * A KeyboardEvent's key, location and keyCode (0 when not known), and Modifier bits. Returns false for a key that
   * Flash does not have.
   */
  const key = (isDown: boolean, name: string, modifiers: number, location = 0, keyCode = 0): boolean => {
    const windowsCode = windowsKeyCode(keyCode);
    if (isSurrogatePair(name)) {
      if (isDown) {
        text(name);
      }

      return true;
    }

    if (name === 'Dead') {
      return deadKey(isDown, modifiers, windowsCode);
    }

    const special = FLASH_KEYS[name];
    const isSpecial = special !== undefined;
    if (!isSpecial && (name.length !== 1 || name.charCodeAt(0) < 33)) {
      return false;
    }

    const isKnown = !isSpecial && keyCode <= 254 && keyCode !== INPUT_METHOD;
    queue.push({
      kind: 'key',
      code: isSpecial ? special : name.charCodeAt(0),
      isSpecial,
      flags:
        (isDown ? KEY_DOWN : KEY_UP) |
        ((modifiers & ALL_MODIFIERS) << MODIFIERS_SHIFT) |
        ((name === 'NumLock' ? 0 : location & 3) << LOCATION_SHIFT) |
        ((isKnown ? windowsCode : 0) << KEY_CODE_SHIFT),
    });
    return true;
  };

  /** Key.isDown: apart from the events, for keys the movie gets none of. null: every key. */
  const keyState = (code: number | null, isDown: boolean) => {
    queue.push({ kind: 'keyState', code, isDown });
  };

  /**
   * x and y in the canvas's own pixels. A right press may take a callback: it gets null when the movie took the button
   * (Flash then shows no menu), or else the menu to show.
   */
  const mouse = (
    type: number,
    x: number,
    y: number,
    buttons: number,
    onMenu?: (menu: Menu | null) => void,
  ) => {
    if (type >= MouseEventType.LeftDown && type <= MouseEventType.MiddleUp) {
      keyState(BUTTON_KEY_CODES[(type - 1) >> 1], type % 2 === 1);
    }

    const last = queue[queue.length - 1];
    if (type === MouseEventType.Move && last?.kind === 'mouse' && last.type === MouseEventType.Move) {
      Object.assign(last, { x, y, buttons });
      return;
    }

    queue.push({ kind: 'mouse', type, x, y, buttons, onMenu });
  };

  const setKeyState = (code: number | null, isDown: boolean) => {
    if (code === null) {
      down.clear();
      return;
    }

    const windowsCode = windowsKeyCode(code);
    if (!isDown) {
      down.delete(windowsCode);
    } else if (!down.has(windowsCode)) {
      down.add(windowsCode);
      if (!toggled.delete(windowsCode)) {
        toggled.add(windowsCode);
      }
    }
  };

  /** Hands the queue to the player: yields each call to make, and goes on when it has been made. */
  function* deliver(): Generator<PlayerCall, void, number> {
    for (let event = queue.shift(); event; event = queue.shift()) {
      switch (event.kind) {
        case 'keyState':
          setKeyState(event.code, event.isDown);
          break;

        case 'lock':
          if (event.isOn) {
            toggled.add(event.code);
          } else {
            toggled.delete(event.code);
          }

          break;

        case 'key':
          yield ['reflashed_key', event.code, Number(event.isSpecial), event.flags];
          break;

        case 'focus':
          yield ['reflashed_focus', Number(event.isOn)];
          break;

        case 'resize':
          options.screen = event.screen;
          yield ['fw_resize'];
          memory.exports.reflashed_invalidate();
          break;

        case 'mouse':
          yield ['reflashed_mouse', event.type, event.x | 0, event.y | 0, event.buttons];
          event.onMenu?.(readMenu());
      }
    }
  }

  const imports: HostImports = {
    host_key_down: (code: number) => Number(down.has(code)),
    host_key_toggled: (code: number) => Number(toggled.has(code)),
  };

  return {
    imports,
    deliver,
    text,
    key,
    keyState,
    mouse,
    /** Caps Lock (20), Num Lock (144) and Scroll Lock (145) as the system has them. */
    lockState: (code: number, isOn: boolean) => {
      queue.push({ kind: 'lock', code, isOn });
    },
    /** The player got or lost the keyboard focus. */
    focus: (isOn: boolean) => {
      queue.push({ kind: 'focus', isOn });
    },
    /** The stage's size in CSS pixels, and the device's pixels in one. */
    resize: (width: number, height: number, scale: number) => {
      queue.push({ kind: 'resize', screen: [width, height, scale || 1] });
    },
  };
}
