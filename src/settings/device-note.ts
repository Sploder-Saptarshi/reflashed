// What a browser adds to the panel's camera and microphone tabs: it asks before it gives a device (Adobe's camera picture
// starts with a click; the microphone's meter does here too, instead of asking because the tab was opened), and it may
// refuse. The note is over an empty corner of the tab.

import type { Capture } from '../player/capture';
import { CAMERA, MICROPHONE, type Kind } from '../player/capture/devices';

const CHECK_INTERVAL = 150;

/** Places in the panel. */
const TOP = 57;
const PLACES = {
  [CAMERA]: { left: 78, width: 126 },
  [MICROPHONE]: { left: 143, width: 62 },
};

const NAMES = { [CAMERA]: 'camera', [MICROPHONE]: 'microphone' };

function describe(kind: Kind, capture: Capture): { text: string; canAsk?: boolean } {
  const isMicrophone = kind === MICROPHONE;
  switch (capture.state(kind)) {
    case 'prompt':
      return isMicrophone ? { text: 'Click here to test the microphone.', canAsk: true } : { text: '' };
    case 'asking':
      return { text: 'Waiting for your answer to the browser.' };
    case 'denied':
      return { text: `The browser blocks the ${NAMES[kind]} on this site.` };
    case 'busy':
      return { text: `The ${NAMES[kind]} is in use or does not work.`, canAsk: true };
    case 'none':
      return { text: 'The browser gives devices only to https pages.' };
    case 'missing':
      return { text: isMicrophone ? 'No microphone found.' : '' };
    default:
      return { text: '' };
  }
}

/** `getDevice`: the kind that the tab in front is about. */
export function createDeviceNote(getDevice: () => { kind: Kind; capture: Capture } | null) {
  const element = document.createElement('div');
  element.className = 'device-note';

  const update = () => {
    const device = getDevice();
    const { text, canAsk } = device ? describe(device.kind, device.capture) : { text: '', canAsk: false };
    element.textContent = text;
    element.classList.toggle('is-link', !!canAsk);
    if (device) {
      const { left, width } = PLACES[device.kind];
      Object.assign(element.style, { left: left + 'px', top: TOP + 'px', width: width + 'px' });
    }
  };

  /** Asks the browser for the device: by a click. */
  const request = () => {
    const device = getDevice();
    if (device && (device.kind === MICROPHONE || device.capture.state(device.kind) === 'busy')) {
      device.capture.request(device.kind);
    }
  };

  element.addEventListener('click', request);
  const timer = setInterval(update, CHECK_INTERVAL);

  return { element, request, close: () => clearInterval(timer) };
}
