// Getting tracks: from the browser, from another player of the page, or the one that was used a moment ago.

import { CAMERA, type Kind } from './devices';
import type { CaptureState } from './state';

/** Milliseconds a track waits to be used: the one the browser's question gave, and one the movie has let go. */
export const KEEP_GIVEN = 5000;
/** (A movie that changes the size stops and starts the camera.) */
export const KEEP_RELEASED = 1000;

const isMissingDevice = (e: unknown) => /^(Overconstrained|NotFound)Error$/.test((e as Error).name);

/** With an exact device that went away: any other. */
export async function getUserMedia(constraints: MediaStreamConstraints): Promise<MediaStream> {
  try {
    return await navigator.mediaDevices.getUserMedia(constraints);
  } catch (e) {
    const wishes = Object.entries(constraints) as [string, MediaTrackConstraints][];
    if (!isMissingDevice(e) || !wishes.some(([, wish]) => wish.deviceId)) {
      throw e;
    }

    const anyDevice = wishes.map(([kind, { deviceId: _, ...wish }]): [string, MediaTrackConstraints] => [
      kind,
      wish,
    ]);
    return navigator.mediaDevices.getUserMedia(Object.fromEntries(anyDevice));
  }
}

/** `othersTracks`: what the page's other players have running. */
export function createTracks(
  { context, kinds }: CaptureState,
  othersTracks: (kind: Kind) => MediaStreamTrack[],
) {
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

    return othersTracks(kind)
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

  return { keep: keepTrack, get: getTrack };
}

export type Tracks = ReturnType<typeof createTracks>;
