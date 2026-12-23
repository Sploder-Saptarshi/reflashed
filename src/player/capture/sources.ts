// The cameras and microphones that the movie uses: starting them when they may be used, and stopping them.

import { Camera } from './camera';
import { CAMERA, type Kind, MICROPHONE } from './devices';
import { Microphone } from './microphone';
import { type CaptureState, isRefusal } from './state';
import { KEEP_RELEASED, type Tracks } from './tracks';

export function createSources(state: CaptureState, tracks: Tracks) {
  const { context, kinds } = state;
  /** By the device's index. */
  const cameras = new Map<number, Camera>();
  /** By the numbers the player knows them by. */
  const microphones = new Map<number, Microphone>();

  const ofKind = (kind: Kind): Map<number, Camera | Microphone> => (kind === CAMERA ? cameras : microphones);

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
    state.log(e, kinds[kind].permissionName + ': ');
    if (isRefusal(e)) {
      kinds[kind].permission = 'denied';
      state.changed |= kind;
    } else {
      kinds[kind].isBusy = true;
    }
  };

  const startCamera = async (camera: Camera) => {
    camera.isStarting = true;
    try {
      const track = await tracks.get(CAMERA, camera.index, cameraWish(camera));
      if (cameras.get(camera.index) !== camera || context.closed) {
        tracks.keep(CAMERA, track, KEEP_RELEASED);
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
      const track = await tracks.get(MICROPHONE, microphone.index, microphoneWish(microphone));
      if (!microphone.isRunning || context.closed) {
        tracks.keep(MICROPHONE, track, KEEP_RELEASED);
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
      tracks.keep(kind, track, KEEP_RELEASED);
    } else {
      track?.stop();
    }
  };

  /** Stops every use of a kind. */
  const release = (kind: Kind) => {
    kinds[kind].spareTrack?.stop();
    kinds[kind].spareTrack = null;
    ofKind(kind).forEach((source) => stop(kind, source));
  };

  /** Starts what the movie runs and may use now. */
  const startAllowed = () => {
    for (const camera of cameras.values()) {
      if (!camera.track && !camera.isStarting && state.mayUse(CAMERA)) {
        void startCamera(camera);
      }
    }

    for (const microphone of microphones.values()) {
      const isIdle = microphone.isRunning && !microphone.track && !microphone.isStarting;
      if (isIdle && state.mayUse(MICROPHONE)) {
        void startMicrophone(microphone);
      }
    }
  };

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

  return {
    cameras,
    microphones,
    ofKind,
    startCamera,
    startMicrophone,
    startAllowed,
    stop,
    release,
    promptConstraints,
  };
}

export type Sources = ReturnType<typeof createSources>;
