// The keyboard, and the keyboard focus.

import type { Cleanup } from '../../common/cleanup';
import type { FlashHost } from '../host/index';
import { Modifier } from '../host/page/input';
import { createInputMethod } from './input-method';

/** The names (KeyboardEvent.key) of Flash's key codes, but for letters, digits and F keys. */
const KEY_NAMES: Record<number, string> = {
  8: 'Backspace',
  9: 'Tab',
  13: 'Enter',
  16: 'Shift',
  17: 'Control',
  18: 'Alt',
  20: 'CapsLock',
  27: 'Escape',
  32: ' ',
  33: 'PageUp',
  34: 'PageDown',
  35: 'End',
  36: 'Home',
  37: 'ArrowLeft',
  38: 'ArrowUp',
  39: 'ArrowRight',
  40: 'ArrowDown',
  45: 'Insert',
  46: 'Delete',
  106: '*',
  107: '+',
  109: '-',
  110: '.',
  111: '/',
  186: ';',
  187: '=',
  188: ',',
  189: '-',
  190: '.',
  191: '/',
  192: '`',
  219: '[',
  220: '\\',
  221: ']',
  222: "'",
};

const LOCKS: [keyCode: number, name: string][] = [
  [20, 'CapsLock'],
  [144, 'NumLock'],
  [145, 'ScrollLock'],
];

/** KeyboardEvent.location of the number pad. */
const NUMBER_PAD = 3;

const IS_MAC = /^Mac/.test(navigator.platform || '');

const isBetween = (code: number, first: number, last: number) => code >= first && code <= last;
const isNumberPadDigit = (code: number) => isBetween(code, 96, 105);

function keyName(code: number): string {
  if (isBetween(code, 48, 57)) {
    return String.fromCharCode(code);
  }

  if (isBetween(code, 65, 90)) {
    return String.fromCharCode(code + 32);
  }

  if (isNumberPadDigit(code)) {
    return String(code - 96);
  }

  if (isBetween(code, 112, 123)) {
    return 'F' + (code - 111);
  }

  return KEY_NAMES[code] ?? '';
}

function modifiersOf(e: KeyboardEvent): number {
  const shift = e.shiftKey ? Modifier.Shift : 0;
  // the right Alt of many keyboards counts as Control and Alt, and types characters
  if (e.getModifierState?.('AltGraph')) {
    return shift;
  }

  return shift | (e.ctrlKey ? Modifier.Control : 0) | (e.altKey ? Modifier.Alt : 0);
}

interface HeldKey {
  key: string;
  location: number;
  keyCode: number;
}

interface KeyboardOptions {
  host: FlashHost;
  canvas: HTMLCanvasElement;
  /** Whose key events go to the movie. */
  target: EventTarget;
  /** The context menu or the Settings panel is up: the movie gets no keys. */
  isBlocked: () => boolean;
}

export function createKeyboard({ host, canvas, target, isBlocked }: KeyboardOptions, cleanup: Cleanup) {
  const { input } = host;
  const takesWholePage = target === window;

  const hasFocus = (field: HTMLElement) => {
    const { activeElement } = canvas.getRootNode() as Document | ShadowRoot;
    const isNowhere = !document.activeElement || document.activeElement === document.body;
    return activeElement === canvas || activeElement === field || (takesWholePage && isNowhere);
  };

  const inputMethod = createInputMethod(host, canvas, hasFocus, cleanup);
  const targets = takesWholePage ? [window] : [target, inputMethod.field];

  /**
   * The keys the movie was told are down. By the physical key: its character can change while it is held, when Shift is
   * let go first.
   */
  const held = new Map<string, HeldKey>();
  const physicalKey = (e: KeyboardEvent) => e.code || e.key;

  const onKeyDown = (e: KeyboardEvent) => {
    if (isBlocked() || e.isComposing) {
      return;
    }

    // the browser's own Paste must run: the text comes with its event
    const isPaste = (e.ctrlKey || e.metaKey) && /^v$/i.test(e.key);

    if (e.metaKey) {
      // Command with these is the player's Control
      if (IS_MAC && /^[acvx]$/i.test(e.key)) {
        input.key(true, e.key, Modifier.Control);
        input.key(false, e.key, Modifier.Control);
        if (!isPaste) {
          e.preventDefault();
        }
      }

      return;
    }

    if (e.keyCode) {
      input.keyState(e.keyCode, true);
    }

    if (e.getModifierState) {
      LOCKS.forEach(([code, name]) => input.lockState(code, e.getModifierState(name)));
    }

    // a key that is held sends more of these, as in Flash Player
    if (input.key(true, e.key, modifiersOf(e), e.location, e.keyCode)) {
      held.set(physicalKey(e), { key: e.key, location: e.location, keyCode: e.keyCode });
    }

    // the input method goes on with a dead key
    const isInputMethods = e.key === 'Dead' && e.target === inputMethod.field;
    if (held.has(physicalKey(e)) && !isPaste && !isInputMethods) {
      e.preventDefault();
    }
  };

  const onKeyUp = (e: KeyboardEvent) => {
    if (e.keyCode) {
      input.keyState(e.keyCode, false);
    }

    const pressed = held.get(physicalKey(e));
    if (!pressed) {
      return;
    }

    held.delete(physicalKey(e));
    const { key, location, keyCode } = pressed;
    if (!input.key(false, e.key, modifiersOf(e), location, e.keyCode || keyCode)) {
      input.key(false, key, modifiersOf(e), location, keyCode);
    }

    e.preventDefault();
  };

  const onPaste = (e: ClipboardEvent) => {
    const text = e.clipboardData?.getData('text/plain');
    if (text && !isBlocked()) {
      host.setClipboard(text);
      e.preventDefault();
    }
  };

  const releaseAll = () => {
    input.keyState(null, false);
    for (const { key, location, keyCode } of held.values()) {
      input.key(false, key, 0, location, keyCode);
    }

    held.clear();
  };

  // The movie hears of the focus as Event.ACTIVATE and DEACTIVATE; many games pause on them. The page's window has it
  // when the movie takes the whole page's keys, or else the movie's element. The player's own menu and Settings panel
  // do not count as elsewhere.
  let isActive = true;

  const setActive = (active: boolean) => {
    if (active !== isActive) {
      isActive = active;
      input.focus(active);
    }
  };

  const onBlur = (e: FocusEvent) => {
    const { relatedTarget } = e;
    const staysHere = relatedTarget === canvas || relatedTarget === inputMethod.field;
    if (e.target !== window && staysHere) {
      return;
    }

    releaseAll();
    if (!isBlocked()) {
      setActive(false);
    }
  };

  for (const element of targets) {
    cleanup.listen(element, 'keydown', onKeyDown);
    cleanup.listen(element, 'keyup', onKeyUp);
    cleanup.listen(element, 'blur', onBlur);
    cleanup.listen(element, 'focus', () => setActive(true));
  }

  for (const element of takesWholePage ? [document] : targets) {
    cleanup.listen(element, 'paste', onPaste);
  }

  /** A key that no keyboard sent, by its name or its Flash key code: a pad's button, or a page's own controls. */
  const press = (isDown: boolean, name: string, code = 0) => {
    if (isBlocked()) {
      return;
    }

    const key = name || keyName(code);
    if (code) {
      input.keyState(code, isDown);
    }

    if (!key || !input.key(isDown, key, 0, isNumberPadDigit(code) ? NUMBER_PAD : 0, code)) {
      return;
    }

    const id = 'press' + (code || key);
    if (isDown) {
      held.set(id, { key, location: 0, keyCode: code });
    } else {
      held.delete(id);
    }
  };

  return { inputMethod, press };
}

export type Keyboard = ReturnType<typeof createKeyboard>;
