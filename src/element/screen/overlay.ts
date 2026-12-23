// Shows and hides the screen over the movie, and the movie itself.

import type { FlashPlayer } from '../../player/options';
import { drawScreen, type ScreenMode } from './start-screen';

export class Overlay {
  private _isBare = false;
  private _hiding = 0;

  constructor(
    private readonly _screen: HTMLElement,
    private readonly _stage: HTMLElement,
    private readonly _onBare: (isBare: boolean) => void,
  ) {}

  show(mode: ScreenMode, title: string, detail = '', fraction = 0): void {
    cancelAnimationFrame(this._hiding);
    this._setBare(false);
    drawScreen(this._screen, mode, title, detail, fraction);
  }

  /** The movie hidden: only the page, and the colour it gives the player, until the first frame or a screen. */
  hideMovie(): void {
    this._setBare(true);
  }

  /** The movie and the screens hidden. */
  hideAll(): void {
    cancelAnimationFrame(this._hiding);
    this._screen.hidden = true;
    this._setBare(true);
  }

  /** The movie shows, from its first frame on. */
  showMovie(player: () => FlashPlayer | undefined): void {
    cancelAnimationFrame(this._hiding);
    if (this._screen.hidden && !this._isBare) {
      return;
    }

    // No fade: the first frame can block the page for a second, and a fade begun before it shows the screen a second
    // time after it
    this._screen.classList.add('out');
    const hide = () => {
      const running = player();
      if (running?.running && !running.frames) {
        this._hiding = requestAnimationFrame(hide);
      } else {
        this._screen.hidden = true;
        this._setBare(false);
      }
    };
    hide();
  }

  private _setBare(isBare: boolean) {
    if (this._isBare === isBare) {
      return;
    }

    this._isBare = isBare;
    this._stage.style.opacity = isBare ? '0' : '';
    this._onBare(isBare);
  }
}
