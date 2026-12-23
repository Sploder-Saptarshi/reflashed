// A gamepad's buttons as keys (option `gamepad`).

/** The standard pad's buttons in the browser's order, by Ruffle's names. */
const BUTTONS = [
  'south',
  'east',
  'west',
  'north',
  'left-trigger',
  'right-trigger',
  'left-trigger-2',
  'right-trigger-2',
  'select',
  'start',
  null, // the sticks
  null,
  'dpad-up',
  'dpad-down',
  'dpad-left',
  'dpad-right',
];

/** Null where the page's permissions policy forbids it. */
function getPads(): (Gamepad | null)[] | null {
  try {
    return [...navigator.getGamepads()];
  } catch {
    return null;
  }
}

/** Returns a function that looks at the pads, for before each frame. `keyCodes`: Flash's, by button. */
export function createGamepad(
  keyCodes: Record<string, number>,
  press: (isDown: boolean, name: string, code: number) => void,
): () => void {
  const buttons = BUTTONS.flatMap((name, index) => {
    const code = name ? Number(keyCodes[name]) : 0;
    return code ? [{ index, code, isDown: false }] : [];
  });

  let isAllowed = !!navigator.getGamepads && buttons.length > 0;

  return () => {
    if (!isAllowed) {
      return;
    }

    const pads = getPads();
    if (!pads) {
      isAllowed = false;
      return;
    }

    for (const button of buttons) {
      const isDown = document.hasFocus() && pads.some((pad) => pad?.buttons[button.index]?.pressed);
      if (isDown !== button.isDown) {
        button.isDown = isDown;
        press(isDown, '', button.code);
      }
    }
  };
}
