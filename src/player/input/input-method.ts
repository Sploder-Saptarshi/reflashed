// Input methods (Chinese, Japanese, accents on a Mac) and a phone's keyboard only work on an editable element. So an
// invisible one takes the keyboard focus from the canvas while a Flash text field has the movie's (UITextField in
// apple/UIKit/UITextField.m). Keys go to the movie from there too; only text that no key brought is read from it.

import type { Cleanup } from '../../common/cleanup';
import type { FlashHost } from '../host/index';

const STYLE = `position: fixed; left: 0; top: 0; width: 1px; height: 1em; padding: 0; border: 0; outline: 0; resize: none;
  opacity: 0; font-size: 16px; pointer-events: none; z-index: -1`;

/** Something for a phone's Backspace to take. */
const FILLING = '  ';

/**
 * Android's keyboards compose every word: it shows as it is typed. A desktop's input method has a window of its own.
 */
const SHOWS_COMPOSITION = /Android/.test(navigator.userAgent);

function createField(): HTMLTextAreaElement {
  const field = document.createElement('textarea');
  field.style.cssText = STYLE;
  field.spellcheck = false;
  field.tabIndex = -1;
  field.setAttribute('aria-hidden', 'true');
  for (const name of ['autocapitalize', 'autocomplete', 'autocorrect']) {
    field.setAttribute(name, 'off');
  }

  return field;
}

export function createInputMethod(
  host: FlashHost,
  canvas: HTMLCanvasElement,
  hasFocus: (field: HTMLElement) => boolean,
  cleanup: Cleanup,
) {
  const { input } = host;
  const field = createField();
  let isOn = false;
  /** What the movie has of the word being composed. */
  let shown = '';

  const focus = () => (isOn ? field : canvas).focus({ preventScroll: true });

  const reset = () => {
    field.value = FILLING;
    field.setSelectionRange(FILLING.length, FILLING.length);
  };

  const tap = (key: string) => {
    input.key(true, key, 0);
    input.key(false, key, 0);
  };

  const showComposition = (text: string) => {
    let same = 0;
    while (same < shown.length && shown[same] === text[same]) {
      same++;
    }

    for (let i = shown.length; i > same; i--) {
      tap('Backspace');
    }

    input.text(text.slice(same));
    shown = text;
  };

  cleanup.listen(field, 'compositionstart', () => {
    shown = '';
  });

  cleanup.listen(field, 'compositionupdate', (e) => {
    if (SHOWS_COMPOSITION) {
      showComposition(e.data || '');
    }
  });

  cleanup.listen(field, 'compositionend', (e) => {
    if (SHOWS_COMPOSITION) {
      showComposition(e.data || '');
    } else if (e.data) {
      input.text(e.data);
    }

    shown = '';
    setTimeout(reset);
  });

  cleanup.listen(field, 'input', (event) => {
    const e = event;
    if (e.isComposing || /Composition/.test(e.inputType)) {
      return;
    }

    if (e.inputType === 'deleteContentBackward') {
      tap('Backspace');
    } else if (/^insert(LineBreak|Paragraph)$/.test(e.inputType)) {
      tap('Enter');
    } else if (e.data) {
      input.text(e.data);
    }

    reset();
  });

  cleanup.add(() => field.remove());

  return {
    field,
    /** The keyboard focus, to the canvas or the field. */
    focus,
    /** A Flash text field got or lost the movie's focus. */
    setOn: (on: boolean) => {
      if (on === isOn) {
        return;
      }

      const hadFocus = hasFocus(field);
      isOn = on;
      if (on) {
        if (!field.isConnected) {
          canvas.parentNode?.append(field);
        }

        reset();
      }

      if (hadFocus) {
        focus();
      }
    },
    /** The input method's window opens by the field: put it by the text that was clicked. */
    moveTo: (x: number, y: number) => {
      field.style.left = x + 'px';
      field.style.top = y + 'px';
    },
  };
}

export type InputMethod = ReturnType<typeof createInputMethod>;
