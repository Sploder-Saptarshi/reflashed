// What the host needs from the player around it (player.ts), made from PlayerOptions and the page.

import type { GLSignatures } from '../../gl/signatures';
import type { FileQuery, Fetch, OpenUrl, PlayerOptions, PrivacyAnswer, StorageRequest } from '../options';
import type { FontTables } from '../text/fonts';

/** A file the visitor picked, or where the movie's file goes. */
export interface PickedFile {
  name: string;
  bytes: Uint8Array;
  /** Milliseconds since 1970. */
  date?: number;
}

export interface SaveTarget {
  name: string;
  write(bytes: Uint8Array<ArrayBuffer>): unknown;
}

export type FileAnswer = PickedFile[] | SaveTarget | null;

type FromPlayer = Pick<
  PlayerOptions,
  | 'asTrace'
  | 'capturePrompt'
  | 'compile'
  | 'eiTarget'
  | 'eiWindow'
  | 'flashVars'
  | 'helperScript'
  | 'hwVideo'
  | 'jit'
  | 'jitTrace'
  | 'lcTrace'
  | 'log'
  | 'objectId'
  | 'replaceUrl'
  | 'rewriteUrl'
  | 'scriptStuck'
  | 'socketProxy'
  | 'trace'
  | 'traceN'
  | 'verbose'
  | 'vfsTrace'
  | 'workers'
>;

export interface HostOptions extends FromPlayer {
  canvas: HTMLCanvasElement;
  gl: WebGL2RenderingContext;
  sigs: GLSignatures;
  /** The stage: CSS width and height, and the device pixel ratio. */
  screen: [width: number, height: number, scale: number];
  /** false: no sound. */
  audio?: boolean;

  /** The movie's web address; none: it keeps AIR's app:/ one. */
  swfUrl?: string;
  /** The movie's file name in the app bundle. */
  swfName: string;
  /** Fetches the movie again, when its bytes were dropped after the first read. */
  swfAgain?: () => Uint8Array | null;
  fetch?: Fetch;
  /** A file by its address relative to the movie, at once. */
  fetchSync(relativeUrl: string): Uint8Array | null;

  fontTables: FontTables;
  textWidth(font: string, size: number, text: string): number;

  /** An HTML parameter or the like, by its number in native/platform/page/page.h. */
  pageParam(which: number): string;
  openURL: OpenUrl;
  fullscreen(on: boolean): void;
  fscommand(command: string, args: string, projector: boolean): void;
  /** A Flash text field got or lost the focus. */
  textInput(on: boolean): void;
  showSettings(panel: number): void;
  setting(name: string): unknown;

  store: PlayerOptions['store'];
  /** What the store's keys start with, for files that are one movie's own. */
  storeKey: string;
  storageLimit(url: string): number;
  storageRequest(request: StorageRequest): void;
  saveFile(name: string, bytes: Uint8Array<ArrayBuffer>): void;
  fileDialog(query: FileQuery): Promise<unknown>;

  privacy(): PrivacyAnswer;
  askPrivacy(answer: (allow: boolean) => void): void;
}
