// Stage.displayState (platform/page/full_screen.c): the browser's full screen. The movie is in full screen at once; it is told when
// the browser refuses, or the visitor leaves with Esc.

import type { Cleanup } from '../../common/cleanup';
import { errorMessage } from '../host/context';
import type { FlashHost } from '../host/index';

/** webkit...: Safari's older names. */
interface WebKitElement {
  webkitRequestFullscreen?: () => void;
}

const LEFT = 0;
const ENTERED = 2;

interface FullScreenOptions {
  host: FlashHost;
  target: HTMLElement;
  /** Entered or left; before the movie hears of it. */
  onChange: (isOn: boolean) => void;
  isRunning: () => boolean;
}

export function createFullScreen({ host, target, onChange, isRunning }: FullScreenOptions, cleanup: Cleanup) {
  let isOn = false;

  const isTargetFullScreen = () => {
    const root = target.getRootNode() as ShadowRoot | Document;
    const element = root.fullscreenElement ?? document.fullscreenElement ?? document.webkitFullscreenElement;
    return element === target;
  };

  const leave = () => {
    if (isTargetFullScreen()) {
      void (document.exitFullscreen ?? document.webkitExitFullscreen)?.call(document);
    }
  };

  const setOn = (on: boolean) => {
    isOn = on;
    onChange(on);
    if (on || isRunning()) {
      host.commands.run('fullscreen', on ? ENTERED : LEFT);
    }
  };

  const enter = async () => {
    const request =
      target.requestFullscreen ?? (target as HTMLElement & WebKitElement).webkitRequestFullscreen;

    try {
      if (!request) {
        throw new Error('no full screen here');
      }

      await request.call(target);
    } catch (e) {
      host.log('[fullscreen] ' + errorMessage(e));
      setOn(false);
      return;
    }

    // the movie may have changed its mind
    if (host.isFullScreen()) {
      setOn(true);
    } else {
      leave();
    }
  };

  for (const event of ['fullscreenchange', 'webkitfullscreenchange'] as 'fullscreenchange'[]) {
    cleanup.listen(document, event, () => {
      if (isOn && !isTargetFullScreen()) {
        setOn(false);
      }
    });
  }

  /** What the movie asks for. */
  return (on: boolean) => {
    if (on) {
      void enter();
    } else {
      leave();
    }
  };
}
