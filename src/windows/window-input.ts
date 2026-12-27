// Mouse and keyboard in a window, as in Windows: only what can be edited has text to select, and the page gets no keys.

const isEditable = (target: EventTarget | null) =>
  !!(target as Partial<Element> | null)?.closest?.('input, textarea, select');

export interface InputOptions {
  focused: () => HTMLElement | null;
  onEscape: () => void;
}

export function handleInput(
  container: HTMLElement,
  frame: HTMLElement,
  { focused, onEscape }: InputOptions,
): void {
  container.addEventListener('mousedown', (e) => {
    // the focus stays where it is
    if (!isEditable(e.target) && !(e.target as Element).closest('button, label, a')) {
      e.preventDefault();
    }
  });
  container.addEventListener('selectstart', (e) => {
    if (!isEditable(e.target)) {
      e.preventDefault();
    }
  });
  container.addEventListener('dragstart', (e) => e.preventDefault());
  container.addEventListener('contextmenu', (e) => e.preventDefault());

  /** Tab goes round in the window. */
  const keepTabInside = (e: KeyboardEvent) => {
    const controls = frame.querySelectorAll<HTMLElement>('button:not(.is-close), input, select, a[href]');
    const usable = [...controls].filter((control) => control.offsetParent && !control.matches(':disabled'));
    if (!usable.length) {
      return;
    }

    const at = usable.indexOf(focused()!);
    const isAtEnd = e.shiftKey ? at <= 0 : at === usable.length - 1;
    if (isAtEnd) {
      e.preventDefault();
      usable[e.shiftKey ? usable.length - 1 : 0].focus();
    }
  };

  const onKeyDown = (e: KeyboardEvent) => {
    if (e.key === 'Escape') {
      e.preventDefault();
      onEscape();
    } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'a' && !isEditable(e.target)) {
      // would select the page
      e.preventDefault();
    } else if (e.key === 'Tab') {
      keepTabInside(e);
    }
  };

  container.addEventListener('keydown', onKeyDown);
  // the page gets none of the keys
  for (const type of ['keydown', 'keyup', 'keypress']) {
    container.addEventListener(type, (e) => e.stopPropagation());
  }
}
