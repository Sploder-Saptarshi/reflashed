// The page's cameras and microphones for the player (platform/media/camera_microphone.c, apple/AudioToolbox/AudioQueue.m), through getUserMedia.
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
import { CAMERA, KINDS, type Kind, MICROPHONE } from './devices';
import { Microphone } from './microphone';
import { createPermissions } from './permissions';
import { createSources } from './sources';
import { CaptureState } from './state';
import { createTracks } from './tracks';

export { CAMERA, MICROPHONE } from './devices';

// host_av_changed's other bits: a choice in the Settings panel
const CHANGED_SETTINGS: Record<string, number> = {
  defaultCamera: 4,
  defaultMicrophone: 8,
  gain: 16,
  echosuppression: 16,
};

const DEFAULT_GAIN = 50;

/** For the Settings panel. */
export type DeviceState = 'none' | 'missing' | 'asking' | 'busy' | PermissionState;

/** What the players of a page know of each other. */
interface Neighbour {
  isGranted(kind: Kind): boolean;
  grant(kind: Kind, deviceId: string): void;
  tracks(kind: Kind): MediaStreamTrack[];
}

const neighbours = new Set<Neighbour>();

export function createCapture(context: HostContext) {
  const { memory, options } = context;
  const others = () => [...neighbours].filter((other) => other !== self);

  const state = new CaptureState(context);
  const { kinds, isSupported } = state;
  const tracks = createTracks(state, (kind) => others().flatMap((other) => other.tracks(kind)));
  const sources = createSources(state, tracks);
  const permissions = createPermissions(state, tracks, sources, (kind, deviceId) =>
    others().forEach((other) => other.grant(kind, deviceId)),
  );
  const { cameras, microphones, startCamera, startMicrophone, stop } = sources;
  const { isMuted } = permissions;
  let lastMicrophoneId = 0;

  const self: Neighbour = {
    isGranted: (kind) => kinds[kind].permission === 'granted',

    grant: permissions.grant,
    tracks: (kind) =>
      [...[...sources.ofKind(kind).values()].map((source) => source.track), kinds[kind].spareTrack].filter(
        (track) => track !== null,
      ),
  };

  let ready: Promise<unknown> = Promise.resolve();
  if (isSupported) {
    ready = Promise.all([state.refreshDevices(), ...KINDS.map(permissions.watch)]);
    navigator.mediaDevices.addEventListener('devicechange', state.refreshDevices);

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
      const bits = state.changed;
      state.changed = 0;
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

    privacyChanged: permissions.privacyChanged,
    request: permissions.request,

    /** Something was chosen in the Settings panel: the player asks for what it is now. */
    settingChanged: (name: string) => {
      state.changed |= CHANGED_SETTINGS[name] ?? 0;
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

    state: (kind: Kind): DeviceState => {
      const { devices, permission, isBusy } = kinds[kind];
      if (!isSupported) {
        return 'none';
      }

      if (!devices.length) {
        return 'missing';
      }

      if (permissions.isAsking(kind)) {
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
      permissions.close();
      KINDS.forEach(sources.release);
      cameras.clear();
      microphones.clear();
      if (isSupported) {
        navigator.mediaDevices.removeEventListener('devicechange', state.refreshDevices);
      }
    },
  };
}

export type Capture = ReturnType<typeof createCapture>;
