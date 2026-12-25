// The one window or panel that can be up on a page, and the movies' questions.

import type { FlashPlayer } from '../player/options';
import { openWindow, type WindowOptions } from '../windows/window';

/** The movie a window belongs to; none for one that a page opens itself. */
export type Owner = FlashPlayer | null | undefined;

/** A movie's request for storage or devices. It gets one answer; when the window goes away without one it is a no. */
export class Question {
  private isAnswered = false;

  constructor(
    readonly kind: 'storage' | 'privacy',
    private readonly onAnswer: (allow: boolean) => void,
  ) {}

  answer(allow: boolean): void {
    if (!this.isAnswered) {
      this.isAnswered = true;
      this.onAnswer(allow);
    }
  }
}

export interface Shown {
  player: Owner;
  question?: Question;
  close(): void;
}

let shown: Shown | null = null;

export const isShown = (window?: Shown) => (window ? shown === window : !!shown);

export function show(window: Shown): void {
  close();
  shown = window;
}

export function close(): void {
  const window = shown;
  window?.close();
  window?.question?.answer(false);
  if (shown === window) {
    shown = null;
  }
}

/** The movie went away: so does its window. */
export function closeFor(player: FlashPlayer): void {
  if (shown?.player === player) {
    close();
  }
}

/** Shows a dialog in place of what is up. */
export function showDialog(
  player: Owner,
  options: Omit<WindowOptions, 'canvas' | 'sounds' | 'onCloseClicked'>,
  question?: Question,
) {
  close();
  const window = openWindow({
    ...options,
    color: player?.startOpts?.windowColor,
    canvas: player?.canvas,
    sounds: player?.startOpts,
    onCloseClicked: close,
  });

  show({
    player,
    question,
    close: () => {
      if (window.close() && player?.canvas && !player.stopped) {
        player.canvas.focus({ preventScroll: true });
      }
    },
  });
  return window;
}

/** The movie looks at its devices again: their permission may have changed. */
export function tellPrivacyChanged(player: Owner): void {
  if (player?.host && !player.stopped) {
    player.host.capture.privacyChanged();
  }
}

/** Where the movie came from. */
export const movieUrl = (player: Owner) => player?.startOpts?.swfUrl || location.href;
