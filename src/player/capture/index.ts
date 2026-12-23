// The page's cameras and microphones for the player (plat/media/capture.c, objc/fw/Audio.m), through getUserMedia.
//
// Two questions stand between a movie and a device: Flash Player's own (the Settings panel's privacy question, for the
// movie's site) and, once that is answered with Allow, the browser's. Until both are answered the Camera or Microphone
// is muted; then the movie gets its status event. The browser shows no names before that, and only one device of each
// kind.
//
// The players of a page (the panel is one) know of each other: a permission given to one is given to all, and a device
// in use is shared. (Safari on iOS stops the first use of a camera when it is opened again; Firefox would ask again.)

import type { HostContext, HostImports } from '../host/context';
import { Camera } from './camera';
import { CAMERA, DeviceKind, KINDS, type Kind, MICROPHONE } from './devices';
import { Microphone } from './microphone';

export { CAMERA, MICROPHONE } from './devices';

const BOTH = CAMERA | MICROPHONE;

// host_av_changed's other bits: a choice in the Settings panel
const CHANGED_SETTINGS: Record<string, number> = {
  defaultCamera: 4,
  defaultMicrophone: 8,
  gain: 16,
  echosuppression: 16,
};

/** Milliseconds a track waits to be used: the one the browser's question gave, and one the movie has let go. */
const KEEP_GIVEN = 5000;
/** (A movie that changes the size stops and starts the camera.) */
const KEEP_RELEASED = 1000;

const DEFAULT_GAIN = 50;

/** What the browser says when the visitor, or a policy, does not allow it. */
const isRefusal = (e: unknown) => /^(NotAllowed|Security)Error$/.test((e as Error).name);
const isMissingDevice = (e: unknown) => /^(Overconstrained|NotFound)Error$/.test((e as Error).name);
const describeError = (e: unknown) => `${(e as Error).name}: ${(e as Error).message}`;

/** For the Settings panel. */
export type DeviceState = 'none' | 'missing' | 'asking' | 'busy' | PermissionState;

/** What the players of a page know of each other. */
interface Neighbour {
  isGranted(kind: Kind): boolean;
  grant(kind: Kind, deviceId: string): void;
  tracks(kind: Kind): MediaStreamTrack[];
}

const neighbours = new Set<Neighbour>();

/** With an exact device that went away: any other. */
async function getUserMedia(constraints: MediaStreamConstraints): Promise<MediaStream> {
  try {
    return await navigator.mediaDevices.getUserMedia(constraints);
  } catch (e) {
    const wishes = Object.entries(constraints) as [string, MediaTrackConstraints][];
    if (!isMissingDevice(e) || !wishes.some(([, wish]) => wish.deviceId)) {
      throw e;
    }

    const anyDevice = wishes.map(([kind, { deviceId: _, ...wish }]) => [kind, wish]);
    return navigator.mediaDevices.getUserMedia(Object.fromEntries(anyDevice));
  }
}

export function createCapture(context: HostContext) {
  const { memory, options, logVerbose } = context;
  // not on pages without https
  const isSupported = !!navigator.mediaDevices?.getUserMedia;

  const chosenName = (setting: string) => String(options.setting(setting) || '');
  const kinds: Record<Kind, DeviceKind> = {
    [CAMERA]: new DeviceKind(CAMERA, chosenName),
    [MICROPHONE]: new DeviceKind(MICROPHONE, chosenName),
  };

  /** By the device's index. */
  const cameras = new Map<number, Camera>();
  const microphones = new Map<number, Microphone>();
  let lastMicrophoneId = 0;

  // bits of kinds:
  /** What the player does not know yet (and the settings' bits). */
  let changed = 0;
  /** What Flash Player's question is about. */
  let asked = 0;
  /** What the browser's question is about. */
  let prompting = 0;
  /** What the visitor asked for with a click in the Settings panel. */
  let requested = 0;

  let isAsking = false;
  /** The visitor said no: not asked again unless they use the panel. */
  let isRefused = false;

  const isIn = (bits: number) => (kind: Kind) => !!(bits & kind);

  const refresh = async () => {
    let devices: MediaDeviceInfo[] = [];
    try {
      devices = await navigator.mediaDevices.enumerateDevices();
    } catch (e) {
      logVerbose('[capture] ' + describeError(e));
    }

    KINDS.forEach((kind) => kinds[kind].update(devices));
  };

  // ---- tracks

  /** Keeps a track for whoever wants the device next. */
  const keepTrack = (kind: Kind, track: MediaStreamTrack, milliseconds: number) => {
    const state = kinds[kind];
    if (state.spareTrack || context.closed) {
      track.stop();
      return;
    }

    state.spareTrack = track;
    setTimeout(() => {
      if (state.spareTrack === track) {
        state.spareTrack = null;
        track.stop();
      }
    }, milliseconds);
  };

  /** A copy of a track that another player of the page has. */
  const borrowTrack = (kind: Kind, index: number): MediaStreamTrack | undefined => {
    const state = kinds[kind];
    if (!state.devices[index]?.deviceId) {
      return undefined;
    }

    return [...neighbours]
      .filter((other) => other !== self)
      .flatMap((other) => other.tracks(kind))
      .find(
        (track) =>
          track.readyState === 'live' && track.getSettings().deviceId && state.isTrackOf(track, index),
      )
      ?.clone();
  };

  const getTrack = async (
    kind: Kind,
    index: number,
    constraints: MediaTrackConstraints,
  ): Promise<MediaStreamTrack> => {
    const state = kinds[kind];
    const spare = state.spareTrack;

    if (spare?.readyState === 'live' && state.isTrackOf(spare, index)) {
      state.spareTrack = null;
      await spare.applyConstraints(constraints).catch(() => {});
      return spare;
    }

    const borrowed = borrowTrack(kind, index);
    if (borrowed) {
      if (kind === CAMERA) {
        await borrowed.applyConstraints(constraints).catch(() => {});
      }

      return borrowed;
    }

    const stream = await getUserMedia({ [state.trackKind]: constraints });
    return stream.getTracks()[0];
  };

  const cameraWish = (camera: Camera) => ({
    ...camera.constraints,
    ...kinds[CAMERA].constraint(camera.index),
  });
  const microphoneWish = (microphone: Microphone) => ({
    ...microphone.constraints,
    ...kinds[MICROPHONE].constraint(microphone.index),
  });

  /** Opening a device failed. */
  const reportFailure = (kind: Kind, e: unknown) => {
    logVerbose(`[capture] ${kinds[kind].permissionName}: ${describeError(e)}`);
    if (isRefusal(e)) {
      kinds[kind].permission = 'denied';
      changed |= kind;
    } else {
      kinds[kind].isBusy = true;
    }
  };

  const startCamera = async (camera: Camera) => {
    camera.isStarting = true;
    try {
      const track = await getTrack(CAMERA, camera.index, cameraWish(camera));
      if (cameras.get(camera.index) !== camera || context.closed) {
        keepTrack(CAMERA, track, KEEP_RELEASED);
      } else {
        await camera.play(track);
      }
    } catch (e) {
      reportFailure(CAMERA, e);
    } finally {
      camera.isStarting = false;
    }
  };

  const startMicrophone = async (microphone: Microphone) => {
    microphone.isStarting = true;
    try {
      const track = await getTrack(MICROPHONE, microphone.index, microphoneWish(microphone));
      if (!microphone.isRunning || context.closed) {
        keepTrack(MICROPHONE, track, KEEP_RELEASED);
      } else {
        await microphone.listen(track);
      }
    } catch (e) {
      reportFailure(MICROPHONE, e);
    } finally {
      microphone.isStarting = false;
    }
  };

  const stop = (kind: Kind, source: Camera | Microphone, keep = false) => {
    const track = source.detach();
    if (track && keep) {
      keepTrack(kind, track, KEEP_RELEASED);
    } else {
      track?.stop();
    }
  };

  /** Stops every use of a kind. */
  const release = (kind: Kind) => {
    const state = kinds[kind];
    state.spareTrack?.stop();
    state.spareTrack = null;
    (kind === CAMERA ? cameras : microphones).forEach((source) => stop(kind, source));
  };

  /** Starts what the movie runs and may use now. */
  const startAllowed = () => {
    for (const camera of cameras.values()) {
      if (!camera.track && !camera.isStarting && !isMuted(CAMERA, false)) {
        void startCamera(camera);
      }
    }

    for (const microphone of microphones.values()) {
      const isIdle = microphone.isRunning && !microphone.track && !microphone.isStarting;
      if (isIdle && !isMuted(MICROPHONE, false)) {
        void startMicrophone(microphone);
      }
    }
  };

  // ---- the questions

  /** What the browser's question is about: what the movie runs, or else the usual. */
  const promptConstraints = (wanted: number): MediaStreamConstraints => {
    const constraints: MediaStreamConstraints = {};
    if (wanted & CAMERA) {
      const camera = [...cameras.values()].pop();
      constraints.video = camera ? cameraWish(camera) : { width: { ideal: 640 }, height: { ideal: 480 } };
    }

    if (wanted & MICROPHONE) {
      const microphone = [...microphones.values()].pop() ?? new Microphone(0, 1, 1, true);
      constraints.audio = microphoneWish(microphone);
    }

    return constraints;
  };

  /** The browser's question, for one or both kinds at once. */
  const promptBrowser = async (bits: number): Promise<void> => {
    const open = KINDS.filter(isIn(bits & ~prompting));
    const wanted = open.filter((kind) => kinds[kind].permission === 'prompt');

    // answered already
    open.filter((kind) => !wanted.includes(kind)).forEach((kind) => (changed |= kind));
    if (!wanted.length) {
      startAllowed();
      return;
    }

    const wantedBits = wanted.reduce((sum, kind) => sum | kind, 0);
    prompting |= wantedBits;
    try {
      const stream = await getUserMedia(promptConstraints(wantedBits));
      for (const track of stream.getTracks()) {
        const kind = track.kind === 'video' ? CAMERA : MICROPHONE;
        const state = kinds[kind];

        state.permission = 'granted';
        state.isBusy = false;
        state.givenId = track.getSettings().deviceId ?? '';
        keepTrack(kind, track, KEEP_GIVEN);
      }

      await refresh();
      for (const other of neighbours) {
        if (other !== self) {
          wanted.forEach((kind) => other.grant(kind, kinds[kind].givenId));
        }
      }
    } catch (e) {
      logVerbose('[capture] ' + describeError(e));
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
    changed |= wantedBits;
    if (!context.closed) {
      startAllowed();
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
        changed |= BOTH;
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
    const state = kinds[kind];
    const privacy = options.privacy();
    if (privacy === 'deny' || (privacy === 'ask' && isRefused)) {
      return;
    }

    if (state.permission === 'denied') {
      // the browser has said no: nothing to ask
      if (!state.isDenialReported) {
        state.isDenialReported = true;
        changed |= kind;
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
    if (!isSupported) {
      return true;
    }

    const isAllowed = options.privacy() === 'allow';
    const muted = KINDS.filter(isIn(bits)).filter(
      (kind) => !isAllowed || kinds[kind].permission !== 'granted',
    );
    if (ask) {
      muted.forEach(askFor);
    }

    return muted.length > 0;
  };

  // ---- the browser's changes

  const watchedPermissions: PermissionStatus[] = [];

  /** The browser may have an answer for this site already, and the visitor can change it in the browser's own menu. */
  const watchPermission = async (kind: Kind) => {
    const state = kinds[kind];
    let status: PermissionStatus;
    try {
      status = await navigator.permissions.query({ name: state.permissionName });
    } catch {
      // not known here (Firefox, Safari): asked when a movie wants the device
      return;
    }

    if (context.closed) {
      return;
    }

    watchedPermissions.push(status);
    if (state.permission === 'prompt') {
      state.permission = status.state;
    }

    status.onchange = () => {
      if (context.closed || prompting & kind) {
        return;
      }

      const wasGranted = state.permission === 'granted';
      state.permission = status.state;
      if (status.state === 'denied') {
        release(kind);
      }

      if (wasGranted !== (status.state === 'granted') && options.privacy() === 'allow') {
        changed |= kind;
        startAllowed();
      }
    };
  };

  const self: Neighbour = {
    isGranted: (kind) => kinds[kind].permission === 'granted',

    grant: (kind, deviceId) => {
      const state = kinds[kind];
      if (context.closed || state.permission === 'granted') {
        return;
      }

      Object.assign(state, { permission: 'granted', isBusy: false, givenId: deviceId });
      void refresh().then(() => {
        if (!context.closed) {
          changed |= kind;
          startAllowed();
        }
      });
    },

    tracks: (kind) =>
      [
        ...[...(kind === CAMERA ? cameras : microphones).values()].map((source) => source.track),
        kinds[kind].spareTrack,
      ].filter((track) => track !== null),
  };

  let ready: Promise<unknown> = Promise.resolve();
  if (isSupported) {
    ready = Promise.all([refresh(), ...KINDS.map(watchPermission)]);
    navigator.mediaDevices.addEventListener('devicechange', refresh);

    for (const kind of KINDS) {
      if ([...neighbours].some((other) => other.isGranted(kind))) {
        kinds[kind].permission = 'granted';
      }
    }

    neighbours.add(self);
  }

  const hasEchoCancellation = () => !!options.setting('echosuppression');

  const imports: HostImports = {
    host_cap_count: (kind: Kind) => kinds[kind].devices.length,
    host_cap_name: (kind: Kind, index: number, at: number, size: number) => {
      memory.writeString(at, size, kinds[kind].nameOf(index));
      return 1;
    },
    // the name of the one chosen in the Settings panel
    host_cap_default: (kind: Kind, at: number, size: number) => {
      const name = kinds[kind].chosenName;
      if (name) {
        memory.writeString(at, size, name);
      }

      return Number(!!name);
    },
    host_mic_gain: () => {
      const gain = Number(options.setting('gain'));
      return gain >= 0 ? Math.round(gain) : DEFAULT_GAIN;
    },
    host_mic_echo: () => Number(hasEchoCancellation()),

    host_av_muted: (bits: number, ask: number) => Number(isMuted(bits, !!ask)),
    host_av_changed: () => {
      const bits = changed;
      changed = 0;
      return bits;
    },

    host_cam_start: (index: number, width: number, height: number, frameRate: number) => {
      const camera = new Camera(index, width, height, frameRate);
      cameras.set(index, camera);
      if (!isMuted(CAMERA, true)) {
        void startCamera(camera);
      }
    },
    host_cam_stop: (index: number) => {
      const camera = cameras.get(index);
      if (camera) {
        cameras.delete(index);
        stop(CAMERA, camera, true);
      }
    },
    host_cam_fresh: (index: number) => Number(cameras.get(index)?.hasNewPicture ?? false),
    host_cam_pull: (index: number, at: number, width: number, height: number) => {
      const picture = cameras.get(index)?.pull(width, height);
      if (picture) {
        memory.bytes.set(picture, at);
      }

      return Number(!!picture);
    },

    host_mic_open: (index: number, sampleRate: number, channels: number, echo: number) => {
      const id = ++lastMicrophoneId;
      const cancelsEcho = !!echo || hasEchoCancellation();
      microphones.set(id, new Microphone(Math.max(0, index), sampleRate, channels, cancelsEcho));
      return id;
    },
    host_mic_run: (id: number, on: number) => {
      const microphone = microphones.get(id);
      if (!microphone) {
        return;
      }

      microphone.isRunning = !!on;
      if (!on) {
        stop(MICROPHONE, microphone, true);
      } else if (!isMuted(MICROPHONE, true)) {
        void startMicrophone(microphone);
      }
    },
    host_mic_avail: (id: number) => microphones.get(id)?.available ?? 0,
    host_mic_read: (id: number, at: number, frames: number, bits: number) => {
      const microphone = microphones.get(id)!;
      const count = frames * microphone.channels;

      if (bits === 16) {
        microphone.read(new Int16Array(memory.buffer, at, count), 0x7fff);
      } else {
        microphone.read(new Int8Array(memory.buffer, at, count), 0x7f);
      }
    },
    host_mic_close: (id: number) => {
      const microphone = microphones.get(id);
      if (microphone) {
        microphones.delete(id);
        microphone.isRunning = false;
        stop(MICROPHONE, microphone, true);
      }
    },
  };

  return {
    imports,
    /** The devices are known. */
    ready,

    /** The Settings panel's Allow or Deny. */
    privacyChanged: () => {
      isRefused = false;
      changed |= BOTH;
      if (options.privacy() === 'deny') {
        KINDS.forEach(release);
      } else {
        startAllowed();
      }
    },

    /** Something was chosen in the Settings panel: the player asks for what it is now. */
    settingChanged: (name: string) => {
      changed |= CHANGED_SETTINGS[name] ?? 0;
      if (name !== 'echosuppression') {
        return;
      }

      // no browser changes it in a running track
      for (const microphone of microphones.values()) {
        microphone.hasEchoCancellation = hasEchoCancellation();
        if (microphone.track) {
          stop(MICROPHONE, microphone);
          void startMicrophone(microphone);
        }
      }
    },

    /** A click in the Settings panel asks for the device; one that was busy is tried again. */
    request: (kind: Kind) => {
      const state = kinds[kind];
      if (!isSupported || options.privacy() !== 'allow' || prompting & kind) {
        return;
      }

      requested |= kind;
      if (state.permission === 'denied' && state.isBusy) {
        state.permission = 'prompt';
        state.isBusy = false;
      }

      if (state.permission === 'prompt') {
        void promptBrowser(kind);
      }
    },

    state: (kind: Kind): DeviceState => {
      const { devices, permission, isBusy } = kinds[kind];
      if (!isSupported) {
        return 'none';
      }

      if (!devices.length) {
        return 'missing';
      }

      if (prompting & kind) {
        return 'asking';
      }

      return permission === 'denied' && isBusy ? 'busy' : permission;
    },

    microphoneName: () => (kinds[MICROPHONE].devices.length ? kinds[MICROPHONE].nameOf(0) : ''),

    /** How many are on. */
    get active() {
      const count = (sources: Map<number, Camera | Microphone>) =>
        [...sources.values()].filter((source) => source.track).length;
      return { cameras: count(cameras), microphones: count(microphones) };
    },

    close: () => {
      neighbours.delete(self);
      watchedPermissions.forEach((status) => {
        status.onchange = null;
      });
      KINDS.forEach(release);
      cameras.clear();
      microphones.clear();
      if (isSupported) {
        navigator.mediaDevices.removeEventListener('devicechange', refresh);
      }
    },
  };
}

export type Capture = ReturnType<typeof createCapture>;
