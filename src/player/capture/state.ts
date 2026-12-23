// What the parts of the capture code share: the devices of each kind, and what the player has not heard of yet.

import type { HostContext } from '../host/context';
import { CAMERA, DeviceKind, KINDS, type Kind, MICROPHONE } from './devices';

/** What the browser says when the visitor, or a policy, does not allow it. */
export const isRefusal = (e: unknown) => /^(NotAllowed|Security)Error$/.test((e as Error).name);

export class CaptureState {
  /** Not on pages without https. */
  readonly isSupported = !!navigator.mediaDevices?.getUserMedia;
  readonly kinds: Record<Kind, DeviceKind>;
  /** Bits of kinds, and the settings' (CHANGED_SETTINGS): host_av_changed. */
  changed = 0;

  constructor(readonly context: HostContext) {
    const chosenName = (setting: string) => String(context.options.setting(setting) || '');
    this.kinds = {
      [CAMERA]: new DeviceKind(CAMERA, chosenName),
      [MICROPHONE]: new DeviceKind(MICROPHONE, chosenName),
    };
  }

  /** Both Flash Player's question and the browser's are answered with yes. */
  mayUse(kind: Kind): boolean {
    return (
      this.isSupported &&
      this.context.options.privacy() === 'allow' &&
      this.kinds[kind].permission === 'granted'
    );
  }

  readonly refreshDevices = async () => {
    let devices: MediaDeviceInfo[] = [];
    try {
      devices = await navigator.mediaDevices.enumerateDevices();
    } catch (e) {
      this.log(e);
    }

    KINDS.forEach((kind) => this.kinds[kind].update(devices));
  };

  log(e: unknown, what = '') {
    this.context.logVerbose(`[capture] ${what}${(e as Error).name}: ${(e as Error).message}`);
  }
}
