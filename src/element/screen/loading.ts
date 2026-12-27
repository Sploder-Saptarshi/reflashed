// How far the start of a movie is, and what the loading screen says about it.

import { type Download, isPlayerLocal, newDownload, wasmDownload } from '../runtime';
import { downloadedPart } from './start-screen';

/** What the screens call a movie: never by its file's name. */
export const MOVIE_LABEL = 'Flash movie';

/** 'wait': all is in, but another movie is starting. */
export type LoadingStage = '' | 'wait' | 'player' | 'start';

export interface Loading {
  /** 0 to 1; never goes back. */
  fraction: number;
  movie: Download;
  stage: LoadingStage;
}

export const newLoading = (): Loading => ({ fraction: 0, movie: newDownload(), stage: '' });

/** Brings `fraction` up to date. */
export function advance(load: Loading): void {
  const { movie, stage } = load;
  // with the player at hand the movie's download is all there is; else the player is the larger one
  const fraction = isPlayerLocal()
    ? downloadedPart(movie)
    : stage === 'start' || stage === 'wait'
      ? 0.9
      : 0.3 * downloadedPart(movie) + 0.55 * downloadedPart(wasmDownload);
  load.fraction = Math.max(load.fraction, fraction);
}

/** What it waits for, and the download if that is one. */
export function describeLoading({ stage, movie }: Loading): [string, Download?] {
  if (stage === 'wait') {
    return ['Waiting for another movie'];
  }

  if (stage === 'start') {
    return ['Starting ' + MOVIE_LABEL];
  }

  if (!movie.done) {
    return ['Downloading ' + MOVIE_LABEL, movie];
  }

  const player = !isPlayerLocal() && !wasmDownload.done && wasmDownload.loaded;
  if (player && downloadedPart(wasmDownload) < 1) {
    return ['Downloading the player', wasmDownload];
  }

  return ['Preparing the player'];
}
