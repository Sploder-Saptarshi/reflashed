// The two questions between a movie and a device: Flash Player's own, then the browser's (see index.ts).

import { CAMERA, KINDS, type Kind, MICROPHONE } from './devices';
import type { Sources } from './sources';
import { type CaptureState, isRefusal } from './state';
import { getUserMedia, KEEP_GIVEN, type Tracks } from './tracks';
import { sum } from '../../common/sum';

export const BOTH = CAMERA | MICROPHONE;

const isIn = (bits: number) => (kind: Kind) => !!(bits & kind);

/** `tellOthers`: the page's other players have the permission too. */
export function createPermissions(
  state: CaptureState,
  tracks: Tracks,
  sources: Sources,
  tellOthers: (kind: Kind, deviceId: string) => void,
) {
  const { context, kinds } = state;
  const { options } = context;

  // bits of kinds:
  /** What Flash Player's question is about. */
  let asked = 0;
  /** What the browser's question is about. */
  let prompting = 0;
  /** What the visitor asked for with a click in the Settings panel. */
  let requested = 0;

  let isAsking = false;
  /** The visitor said no: not asked again unless they use the panel. */
  let isRefused = false;

  /** The browser's question, for one or both kinds at once. */
  const promptBrowser = async (bits: number): Promise<void> => {
    const open = KINDS.filter(isIn(bits & ~prompting));
    const wanted = open.filter((kind) => kinds[kind].permission === 'prompt');

    // answered already
    open.filter((kind) => !wanted.includes(kind)).forEach((kind) => (state.changed |= kind));
    if (!wanted.length) {
      sources.startAllowed();
      return;
    }

    const wantedBits = sum(wanted);
    prompting |= wantedBits;
    try {
      const stream = await getUserMedia(sources.promptConstraints(wantedBits));
      for (const track of stream.getTracks()) {
        const kind = track.kind === 'video' ? CAMERA : MICROPHONE;
        const device = kinds[kind];

        device.permission = 'granted';
        device.isBusy = false;
        device.givenId = track.getSettings().deviceId ?? '';
        tracks.keep(kind, track, KEEP_GIVEN);
      }

      await state.refreshDevices();
      wanted.forEach((kind) => tellOthers(kind, kinds[kind].givenId));
    } catch (e) {
      state.log(e);
      // one of them is missing or busy: each by itself
      if (wantedBits === BOTH && !isRefusal(e)) {
        prompting &= ~wantedBits;
        await Promise.all(KINDS.map(promptBrowser));
        return;
      }

      for (const kind of wanted) {
        Object.assign(kinds[kind], { isBusy: !isRefusal(e), permission: 'denied', isDenialReported: true });
      }
    }

    prompting &= ~wantedBits;
    state.changed |= wantedBits;
    if (!context.closed) {
      sources.startAllowed();
    }
  };

  /** Flash Player's question: one at a time, for all that is asked for meanwhile. */
  const askVisitor = (kind: Kind) => {
    asked |= kind;
    if (isAsking) {
      return;
    }

    const answer = (allow: boolean) => {
      if (!isAsking) {
        return;
      }

      const wanted = asked;
      isAsking = false;
      asked = 0;
      if (allow && options.privacy() !== 'deny') {
        void promptBrowser(wanted);
      } else {
        isRefused = true;
        state.changed |= BOTH;
      }
    };

    isAsking = true;
    setTimeout(() => {
      if (!context.closed) {
        options.askPrivacy(answer);
      }
    }, 0);
  };

  /** Asks whoever has not answered yet, for a device that is muted. */
  const askFor = (kind: Kind) => {
    const device = kinds[kind];
    const privacy = options.privacy();
    if (privacy === 'deny' || (privacy === 'ask' && isRefused)) {
      return;
    }

    if (device.permission === 'denied') {
      // the browser has said no: nothing to ask
      if (!device.isDenialReported) {
        device.isDenialReported = true;
        state.changed |= kind;
      }
    } else if (privacy === 'ask') {
      askVisitor(kind);
    } else {
      // the Settings panel does not raise the browser's question by being opened
      const mayPrompt = !options.capturePrompt || options.capturePrompt(kind) || requested & kind;
      if (!(prompting & kind) && mayPrompt) {
        void promptBrowser(kind);
      }
    }
  };

  const isMuted = (bits: number, ask: boolean): boolean => {
    if (!state.isSupported) {
      return true;
    }

    const muted = KINDS.filter(isIn(bits)).filter((kind) => !state.mayUse(kind));
    if (ask) {
      muted.forEach(askFor);
    }

    return muted.length > 0;
  };

  const watchedPermissions: PermissionStatus[] = [];

  /** The browser may have an answer for this site already, and the visitor can change it in the browser's own menu. */
  const watchPermission = async (kind: Kind) => {
    const device = kinds[kind];
    let status: PermissionStatus;
    try {
      status = await navigator.permissions.query({ name: device.permissionName });
    } catch {
      // not known here (Firefox, Safari): asked when a movie wants the device
      return;
    }

    if (context.closed) {
      return;
    }

    watchedPermissions.push(status);
    if (device.permission === 'prompt') {
      device.permission = status.state;
    }

    status.onchange = () => {
      if (context.closed || prompting & kind) {
        return;
      }

      const wasGranted = device.permission === 'granted';
      device.permission = status.state;
      if (status.state === 'denied') {
        sources.release(kind);
      }

      if (wasGranted !== (status.state === 'granted') && options.privacy() === 'allow') {
        state.changed |= kind;
        sources.startAllowed();
      }
    };
  };

  /** Another player of the page got the permission. */
  const grant = (kind: Kind, deviceId: string) => {
    const device = kinds[kind];
    if (context.closed || device.permission === 'granted') {
      return;
    }

    Object.assign(device, { permission: 'granted', isBusy: false, givenId: deviceId });
    void state.refreshDevices().then(() => {
      if (!context.closed) {
        state.changed |= kind;
        sources.startAllowed();
      }
    });
  };

  return {
    isMuted,
    watch: watchPermission,
    grant,
    isAsking: (kind: Kind) => !!(prompting & kind),

    /** The Settings panel's Allow or Deny. */
    privacyChanged: () => {
      isRefused = false;
      state.changed |= BOTH;
      if (options.privacy() === 'deny') {
        KINDS.forEach(sources.release);
      } else {
        sources.startAllowed();
      }
    },

    /** A click in the Settings panel asks for the device; one that was busy is tried again. */
    request: (kind: Kind) => {
      const device = kinds[kind];
      if (!state.isSupported || options.privacy() !== 'allow' || prompting & kind) {
        return;
      }

      requested |= kind;
      if (device.permission === 'denied' && device.isBusy) {
        device.permission = 'prompt';
        device.isBusy = false;
      }

      if (device.permission === 'prompt') {
        void promptBrowser(kind);
      }
    },

    close: () => {
      watchedPermissions.forEach((status) => {
        status.onchange = null;
      });
    },
  };
}
