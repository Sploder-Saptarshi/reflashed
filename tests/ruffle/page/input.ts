// Plays a test's input.json: Ruffle's events, one after the other, each in a turn of the player of its own.

import type { FlashHost } from '../../../src/player/host';
import type { RuffleInputEvent, RuffleKey } from '../protocol';
import { browserKey, TEXT_CONTROLS } from './keys';
import { sleep } from './sleep';

/** The player's mouse events (src/player/host/page/input.ts) and the bits of held buttons. */
const BUTTONS = {
  Left: { down: 1, up: 2, bit: 1 },
  Right: { down: 3, up: 4, bit: 2 },
  Middle: { down: 5, up: 6, bit: 4 },
};
const MOVE = 0;
const WHEEL = 7;
const CLICKS_SHIFT = 8;
const PIXELS_IN_A_LINE = 33;

const MODIFIERS: Record<string, number> = { Shift: 1, Control: 2, Alt: 4 };

// eslint-disable-next-line no-control-regex
const CONTROL_CHARACTER = /[\x00-\x1f\x7f]/;

class InputPlayer {
  private modifiers = 0;
  private x = 0;
  private y = 0;
  private buttons = 0;
  /** Where the player last saw the mouse. */
  private seen: [x: number, y: number] | null = null;
  /** The key that is down: it types its character by itself. */
  private typed: string | null = null;
  /** A test without text events still means real keys, which type. */
  private readonly hasTextEvents: boolean;

  constructor(
    private readonly host: FlashHost,
    private readonly events: RuffleInputEvent[],
  ) {
    this.hasTextEvents = events.some(({ type }) => type === 'TextInput');
  }

  private moveTo(buttons: number): void {
    if (this.seen?.[0] !== this.x || this.seen[1] !== this.y) {
      this.host.input.mouse(MOVE, this.x, this.y, buttons);
      this.seen = [this.x, this.y];
    }
  }

  private key(ruffleKey: RuffleKey, isDown: boolean, isDead = false): void {
    const key = browserKey(ruffleKey);
    if (!key) {
      return;
    }

    const { name, code, location } = key;
    const modifier = MODIFIERS[name] ?? 0;
    if (isDown) {
      this.modifiers |= modifier;
    }

    this.host.input.keyState(code, isDown);
    this.host.input.key(isDown, isDead ? 'Dead' : name, this.modifiers, location, code);
    this.typed = isDown && !isDead ? name : null;

    if (!isDown) {
      this.modifiers &= ~modifier;
    }
  }

  private textControl(code: string): void {
    const control = TEXT_CONTROLS[code];
    if (!control || this.typed === control[0]) {
      return;
    }

    const [name, modifiers] = control;
    if (name.length === 1) {
      this.host.input.text(name, modifiers);
    } else {
      this.host.input.key(true, name, modifiers);
      this.host.input.key(false, name, modifiers);
    }
  }

  async play(index: number, frameTime: number): Promise<void> {
    const { host } = this;
    const event = this.events[index];
    if (event.pos) {
      [this.x, this.y] = event.pos;
    }

    const button = BUTTONS[event.btn ?? 'Left'];
    switch (event.type) {
      case 'Wait':
        await sleep(frameTime + 2);
        break;

      case 'MouseMove':
        // the same place twice is no move for the player
        if (this.seen?.[0] === this.x && this.seen[1] === this.y) {
          this.y++;
        }

        this.moveTo(this.buttons);
        break;

      case 'MouseDown':
        this.moveTo(this.buttons);
        this.buttons |= button.bit;
        host.input.mouse(
          button.down,
          this.x,
          this.y,
          this.buttons | (((event.index ?? 0) + 1) << CLICKS_SHIFT),
        );
        break;

      case 'MouseUp':
        this.moveTo(this.buttons);
        this.buttons &= ~button.bit;
        host.input.mouse(button.up, this.x, this.y, this.buttons | (1 << CLICKS_SHIFT));
        break;

      case 'MouseWheel':
        host.input.mouse(WHEEL, this.x, this.y, Math.round(event.lines ?? event.pixels! / PIXELS_IN_A_LINE));
        break;

      case 'KeyDown': {
        const character = typeof event.key === 'object' && event.key.Char;
        const typesNothing = character && this.events[index + 1]?.codepoint !== character;
        this.key(event.key!, true, !!(this.hasTextEvents && typesNothing));
        break;
      }

      case 'KeyUp':
        this.key(event.key!, false);
        break;

      case 'FocusLost':
        host.input.focus(false);
        break;

      case 'FocusGained':
        host.input.focus(true);
        break;

      case 'TextInput':
        if (this.typed !== event.codepoint && !CONTROL_CHARACTER.test(event.codepoint!)) {
          host.input.text(event.codepoint!);
        }

        break;

      case 'ImeCommit':
        host.input.text(event.text!);
        break;

      case 'TextControl':
        this.textControl(event.code!);
        break;

      case 'SetClipboardText':
        host.setClipboard(event.text!);
    }
  }
}

export async function playInput(
  host: FlashHost,
  events: RuffleInputEvent[],
  fps: number,
  isRunning: () => boolean,
): Promise<void> {
  const player = new InputPlayer(host, events);

  for (let i = 0; i < events.length && isRunning(); i++) {
    await player.play(i, 1000 / fps);

    // until the player has had a turn; undefined: it was busy
    while (isRunning()) {
      const turn = host.frame();
      if (turn !== undefined) {
        await turn;
        break;
      }

      await sleep(1);
    }
  }
}
