// The file of the movie in a player: the bytes that the page gave, or an address.

import { extension } from '../options/config';
import type { ReflashedPlayer } from '../player-element';
import type { Download } from '../runtime';
import { movieNames, readBody, request, rewriteAddress } from './request';

/** The bytes of a movie; `url`: where they came from (loaderInfo.url, the SharedObjects' folder). */
export interface MovieBytes {
  bytes: Uint8Array;
  name?: string;
  url?: string;
}

/** A bigger file is dropped once the player has read it, and loaded again when needed. */
const KEEP_BYTES = 1 << 20;

export const isBytes = (source: string | MovieBytes): source is MovieBytes =>
  typeof source === 'object' && !!source.bytes;

const withoutProtocol = (url: string) => url.replace(/^\w+:/, '');

export class MovieFile {
  bytes: Uint8Array | null = null;
  /** For the player's file system. */
  name = '';
  /** For the visitor. */
  title = '';
  /** Where it is from, if that is known. */
  url: string | null = null;
  /** Where the same bytes can be had again. */
  again: string | null = null;

  private constructor(private readonly player: ReflashedPlayer) {}

  static from(player: ReflashedPlayer, source: string | MovieBytes): MovieFile {
    const file = new MovieFile(player);
    if (isBytes(source)) {
      file.bytes = source.bytes;
      file.name = source.name || 'movie.swf';
      file.title = source.name || '';
      file.url = source.url ? new URL(source.url, location.href).href : null;
    } else {
      const url = new URL(source, location.href);
      Object.assign(file, movieNames(url));
      file.url = url.href;
    }

    return file;
  }

  /** Gets the bytes, unless the page gave them. */
  async download(progress: Download, onProgress: () => void): Promise<Uint8Array> {
    if (!this.bytes) {
      const address = rewriteAddress(this.player, this.url!);
      const response = await this.request(address);

      // a page that serves its files itself says where they are from
      if (
        extension?.hooked() &&
        /^https?:/.test(response.url) &&
        withoutProtocol(response.url) !== withoutProtocol(address)
      ) {
        this.url = response.url;
      }

      this.bytes = await readBody(response, progress, onProgress);
      this.again = this.canLoadAgain() ? rewriteAddress(this.player, this.url!) : null;
    }

    progress.done = true;
    progress.loaded = this.bytes.length;
    return this.bytes;
  }

  get isLoaded(): boolean {
    return !!(this.bytes || this.again);
  }

  async read(): Promise<Uint8Array> {
    return this.bytes ?? new Uint8Array(await (await this.request(this.again!)).arrayBuffer());
  }

  /** The player has its own copy now. */
  release() {
    if (this.again && this.bytes && this.bytes.length > KEEP_BYTES) {
      this.bytes = null;
    }
  }

  private async request(address: string): Promise<Response> {
    const response = await request(this.player, address);
    if (!response.ok) {
      throw new Error(new URL(address, location.href).pathname + ': HTTP ' + response.status);
    }

    return response;
  }

  /** A second request may give something else if it does not go straight to the address. */
  private canLoadAgain(): boolean {
    return !extension && typeof this.player.option('fetch') !== 'function' && /^https?:/.test(this.url!);
  }
}
